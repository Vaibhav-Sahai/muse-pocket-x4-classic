// The pins, buses and storage around the chip.
#include "panel.h"
#include "simulator.h"
#include "BoardConfig.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <random>

struct sim_spi_device {
    int hz;
};
struct sim_i2c_bus {};
struct sim_i2c_device {};

namespace sim {
World world;
int warnings = 0;
std::unique_ptr<Panel> panel;
} // namespace sim

namespace {
constexpr int GAUGE_ADDRESS = 0x63;
constexpr int CHARGER_PIN = 21; // high while charging

struct Pin {
    gpio_mode_t mode = GPIO_MODE_DISABLE;
    int out = 0;
    bool pull_up = false;
    bool held = false;    // latched: the chip's own changes do not reach the outside
    int held_level = 1;
    bool pressed = false; // a button pulling the pin low
};
Pin pins[GPIO_NUM_MAX];
bool hold_in_deep_sleep = false;

const auto &epd() {
    return BoardConfig::ACTIVE.display;
}

// The level a panel input sees. An undriven line rests high.
int outside_level(int number) {
    const Pin &pin = pins[number];
    if (pin.held) {
        return pin.held_level;
    }
    return pin.mode & GPIO_MODE_OUTPUT ? pin.out : 1;
}

// Panel wires, as last seen, to notice their edges.
int reset_was = 1, clock_was = 0;
int data_line = -1; // the bit the panel is showing, or -1
uint8_t shifted = 0;
int shifted_bits = 0;

void wires_changed() {
    int reset = outside_level(epd().rst), clock = outside_level(epd().sclk);
    if (reset && !reset_was) {
        sim::panel->reset();
    }
    reset_was = reset;
    if (outside_level(epd().cs)) {
        shifted_bits = 0;
        data_line = -1;
    } else if (clock && !clock_was) { // bit-banged by the panel probe
        if (pins[epd().mosi].mode & GPIO_MODE_OUTPUT) {
            shifted = uint8_t(shifted << 1 | outside_level(epd().mosi));
            if (++shifted_bits == 8) {
                shifted_bits = 0;
                sim::panel->byte(outside_level(epd().dc), shifted);
            }
        } else {
            data_line = sim::panel->read_bit();
        }
    }
    clock_was = clock;
}

std::mt19937 dice;

std::map<std::string, uint32_t> storage; // "namespace key" -> value
std::map<nvs_handle_t, std::string> open_handles;

std::string storage_path() {
    return sim::world.state_dir + "/settings.txt";
}

const esp_partition_t other_slot = {0x640000};
bool boot_other_slot = false;
uint64_t wake_pins = 0;
} // namespace

namespace sim {
void set_button(int gpio, bool pressed) {
    pins[gpio].pressed = pressed;
}

bool any_button_down() {
    return std::any_of(std::begin(pins), std::end(pins), [](const Pin &pin) { return pin.pressed; });
}

bool panel_busy() {
    return panel->busy();
}

void set_held_pins(uint64_t mask) {
    for (int i = 0; i < GPIO_NUM_MAX; ++i) {
        pins[i].held = mask >> i & 1;
    }
}

void seed_random(uint32_t seed) {
    dice.seed(seed);
}

void load_storage() {
    std::ifstream file(storage_path());
    std::string space, key;
    uint32_t value;
    while (file >> space >> key >> value) {
        storage[space + " " + key] = value;
    }
}
} // namespace sim

// The battery gauge's own state.
namespace {
uint8_t gauge_mode = 0;       // its MODE register
int gauge_percent = 80;       // stands still while it is not running
int64_t gauge_started_at = 0; // microseconds

bool gauge_starting() {
    return sim::world.gauge == "stuck" || sim::now() < gauge_started_at;
}
} // namespace

void sim::set_gauge(const std::string &condition) {
    world.gauge = condition;
    gauge_mode = condition == "asleep" ? 0xF0 : 0;
    gauge_percent = world.battery;
    gauge_started_at = 0;
}

extern "C" {
const char *esp_err_to_name(esp_err_t err) {
    return err == ESP_OK ? "ESP_OK" : "ESP_FAIL";
}

void sim_error_check(esp_err_t err, const char *what) {
    if (err != ESP_OK) {
        sim_log('E', "sim", "ESP_ERROR_CHECK failed: %s", what);
        abort();
    }
}

uint32_t esp_random(void) {
    return dice();
}

void esp_restart(void) {
    sim::reboot(boot_other_slot ? "crosspoint" : "restart");
}

void *heap_caps_malloc(size_t size, uint32_t) {
    void *memory = malloc(size);
    if (memory) {
        memset(memory, 0xA5, size); // real memory is not zeroed either
    }
    return memory;
}

void heap_caps_free(void *memory) {
    free(memory);
}

// --- pins ---

esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode) {
    pins[pin].mode = mode;
    wires_changed();
    return ESP_OK;
}

esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t pull) {
    pins[pin].pull_up = pull == GPIO_PULLUP_ONLY;
    return ESP_OK;
}

esp_err_t gpio_config(const gpio_config_t *config) {
    for (int i = 0; i < GPIO_NUM_MAX; ++i) {
        if (config->pin_bit_mask >> i & 1) {
            pins[i].mode = config->mode;
            pins[i].pull_up = config->pull_up_en == GPIO_PULLUP_ENABLE;
        }
    }
    wires_changed();
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level) {
    pins[pin].out = level ? 1 : 0;
    wires_changed();
    return ESP_OK;
}

int gpio_get_level(gpio_num_t number) {
    const Pin &pin = pins[number];
    if (!(pin.mode & GPIO_MODE_INPUT)) {
        return 0; // the input buffer is off
    }
    if (number == epd().busy) {
        return sim::panel->busy_level();
    }
    if (number == epd().mosi) {
        return data_line < 0 ? 1 : data_line;
    }
    if (number == CHARGER_PIN) {
        return sim::world.charging;
    }
    if (!pin.pull_up) {
        ++sim::warnings;
        sim_log('W', "sim.pins", "GPIO%d read as a button without its pull-up", int(number));
    }
    return !pin.pressed;
}

esp_err_t gpio_hold_en(gpio_num_t pin) {
    pins[pin].held_level = outside_level(pin);
    pins[pin].held = true;
    return ESP_OK;
}

esp_err_t gpio_hold_dis(gpio_num_t pin) {
    pins[pin].held = false;
    wires_changed();
    return ESP_OK;
}

void gpio_deep_sleep_hold_en(void) {
    hold_in_deep_sleep = true;
}

void gpio_deep_sleep_hold_dis(void) {
    hold_in_deep_sleep = false;
}

// --- sleep ---

esp_err_t esp_sleep_enable_ext1_wakeup_io(uint64_t mask, esp_sleep_ext1_wakeup_mode_t mode) {
    if (mode != ESP_EXT1_WAKEUP_ANY_LOW) {
        return ESP_ERR_INVALID_ARG;
    }
    wake_pins = mask;
    return ESP_OK;
}

void esp_deep_sleep_start(void) {
    if (!hold_in_deep_sleep || !pins[epd().rst].held || !pins[1].held) {
        ++sim::warnings;
        sim_log('W', "sim.pins", "deep sleep without holding the panel reset and power latch pins");
    }
    sim_log('I', "sim", "deep sleep");
    sim::deep_sleep([] {
        for (int i = 0; i < GPIO_NUM_MAX; ++i) {
            if ((wake_pins >> i & 1) && pins[i].pressed) {
                return true;
            }
        }
        return false;
    });
}

// --- SPI: the panel ---

esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t *config, spi_dma_chan_t) {
    bool right = config->mosi_io_num == epd().mosi && config->sclk_io_num == epd().sclk;
    return right ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t spi_bus_add_device(spi_host_device_t, const spi_device_interface_config_t *config,
                             spi_device_handle_t *device) {
    *device = new sim_spi_device{config->clock_speed_hz};
    return ESP_OK;
}

esp_err_t spi_device_acquire_bus(spi_device_handle_t, TickType_t) {
    return ESP_OK;
}

void spi_device_release_bus(spi_device_handle_t) {}

esp_err_t spi_device_polling_transmit(spi_device_handle_t device, spi_transaction_t *transaction) {
    auto *bytes = static_cast<const uint8_t *>(transaction->tx_buffer);
    size_t count = transaction->length / 8;
    int64_t us = int64_t(transaction->length) * 1000000 / device->hz;
    if (us < 50) {
        sim::spend(us + 1);
    } else {
        sim::sleep_for(us); // the other core gets on with its work
    }
    if (!outside_level(epd().cs)) {
        for (size_t i = 0; i < count; ++i) {
            sim::panel->byte(outside_level(epd().dc), bytes[i]);
        }
    }
    return ESP_OK;
}

// --- I2C: the battery gauge ---

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *, i2c_master_bus_handle_t *bus) {
    *bus = new sim_i2c_bus;
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t, uint16_t address, int) {
    return address == GAUGE_ADDRESS && sim::world.battery >= 0 ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t *,
                                    i2c_master_dev_handle_t *device) {
    *device = new sim_i2c_device;
    return ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t device, const uint8_t *send, size_t size,
                              int) {
    if (!device || sim::world.battery < 0 || sim::world.gauge == "silent") {
        return ESP_ERR_TIMEOUT;
    }
    if (size == 2 && send[0] == 0x08) {
        if (gauge_mode == 0x30 && send[1] == 0) {
            gauge_started_at = sim::now() + 3000000;
        }
        gauge_mode = send[1];
    }
    return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const uint8_t *send, size_t,
                                      uint8_t *receive, size_t size, int) {
    if (!device || sim::world.battery < 0 || sim::world.gauge == "silent") {
        return ESP_ERR_TIMEOUT;
    }
    if (gauge_mode == 0 && !gauge_starting()) {
        gauge_percent = sim::world.battery;
    }
    memset(receive, 0, size);
    if (send[0] == 0x00) {
        receive[0] = gauge_starting() ? 0xA0 : 0x0D;
    } else if (send[0] == 0x04) {
        receive[0] = uint8_t(gauge_percent);
    } else if (send[0] == 0x08) {
        receive[0] = gauge_mode;
    }
    return ESP_OK;
}

// --- saved settings ---

esp_err_t nvs_open(const char *space, nvs_open_mode_t mode, nvs_handle_t *handle) {
    std::string prefix = std::string(space) + " ";
    auto first = storage.lower_bound(prefix);
    bool exists = first != storage.end() && first->first.rfind(prefix, 0) == 0;
    if (mode == NVS_READONLY && !exists) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    static nvs_handle_t last = 0;
    *handle = ++last;
    open_handles[last] = prefix;
    return ESP_OK;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value) {
    auto found = storage.find(open_handles.at(handle) + key);
    if (found == storage.end()) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *value = uint8_t(found->second);
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value) {
    storage[open_handles.at(handle) + key] = value;
    return ESP_OK;
}

esp_err_t nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *value) {
    auto found = storage.find(open_handles.at(handle) + key);
    if (found == storage.end()) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *value = found->second;
    return ESP_OK;
}

esp_err_t nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value) {
    storage[open_handles.at(handle) + key] = value;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t) {
    std::ofstream file(storage_path());
    for (const auto &[name, value] : storage) {
        file << name << " " << value << "\n";
    }
    return file.good() ? ESP_OK : ESP_FAIL;
}

void nvs_close(nvs_handle_t handle) {
    open_handles.erase(handle);
}

// --- flash: the slot CrossPoint sits in ---

const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *) {
    return &other_slot;
}

esp_err_t esp_partition_read(const esp_partition_t *, size_t, void *out, size_t size) {
    memset(out, 0xFF, size); // recovery.c decides whether the contents count as CrossPoint
    return ESP_OK;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *) {
    boot_other_slot = true;
    return ESP_OK;
}
}

namespace sim {
uint64_t held_pins() {
    uint64_t mask = 0;
    for (int i = 0; i < GPIO_NUM_MAX; ++i) {
        mask |= uint64_t(pins[i].held && hold_in_deep_sleep) << i;
    }
    return mask;
}
} // namespace sim
