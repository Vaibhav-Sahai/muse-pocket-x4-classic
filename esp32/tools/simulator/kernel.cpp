// FreeRTOS tasks, notifications, semaphores and the clock.
#include "simulator.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

struct sim_task {
    std::condition_variable_any turn;
    unsigned priority = 0;
    bool ready = true;
    uint64_t ready_since = 0; // equal priorities take turns in this order
    int64_t wake_at = INT64_MAX;
    uint32_t notifications = 0;
    bool waiting_for_notification = false;
    sim_semaphore *waiting_for = nullptr;
};

struct sim_semaphore {
    bool available;
};

namespace {
using Clock = std::chrono::steady_clock;
constexpr int64_t NEVER = INT64_MAX;

std::mutex big_lock;
std::condition_variable_any idle; // the waiting scheduler: something changed
std::condition_variable_any done; // the command thread: run_for() is over
std::vector<sim_task *> tasks;
sim_task *running = nullptr;
bool started = false;
thread_local sim_task *me = nullptr;
uint64_t ready_counter = 0;

int64_t clock_us = 0;
int64_t limit_us = 0;
bool at_limit = false;
bool live = false;
double live_speed = 1;
bool live_skips_refreshes = false;
Clock::time_point live_start;
int64_t live_start_us = 0;
std::function<bool()> wakes_from_sleep; // set while in deep sleep

void make_ready(sim_task *task) {
    task->ready = true;
    task->ready_since = ++ready_counter;
    task->wake_at = NEVER;
    task->waiting_for = nullptr;
    task->waiting_for_notification = false;
}

sim_task *next_ready() {
    sim_task *best = nullptr;
    for (sim_task *task : tasks) {
        if (task->ready && (!best || task->priority > best->priority ||
                            (task->priority == best->priority &&
                             task->ready_since < best->ready_since))) {
            best = task;
        }
    }
    return best;
}

int64_t wall_clock_us() {
    auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - live_start).count();
    return live_start_us + int64_t(elapsed * live_speed);
}

void restart_wall_clock() {
    live_start = Clock::now();
    live_start_us = clock_us;
}

// Hand the processor to the next task, letting time pass until there is one.
void schedule() {
    running = nullptr;
    for (;;) {
        if (wakes_from_sleep) {
            if (wakes_from_sleep()) {
                sim::reboot("wake");
            }
        } else {
            for (sim_task *task : tasks) {
                if (task->wake_at <= clock_us) {
                    make_ready(task);
                }
            }
            if ((running = next_ready())) {
                running->turn.notify_all();
                return;
            }
        }
        int64_t next = NEVER;
        if (!wakes_from_sleep) {
            for (sim_task *task : tasks) {
                next = std::min(next, task->wake_at);
            }
        }
        if (live && live_skips_refreshes && next != NEVER && sim::panel_busy() &&
            !sim::any_button_down()) {
            clock_us = std::max(clock_us, next);
            restart_wall_clock();
        } else if (live) {
            int64_t wall = wall_clock_us();
            if (wall - clock_us > int64_t(1000000 * std::max(1.0, live_speed))) {
                restart_wall_clock(); // the computer was asleep or stalled: do not race to catch up
                wall = clock_us;
            }
            if (wall < next) {
                clock_us = std::max(clock_us, wall);
                int64_t wait_us = std::min<int64_t>(next - clock_us, 250000);
                idle.wait_for(big_lock, std::chrono::duration<double, std::micro>(
                                            double(wait_us) / live_speed));
                continue;
            }
            clock_us = std::max(clock_us, next);
        } else if (next <= limit_us) {
            clock_us = std::max(clock_us, next);
        } else {
            clock_us = std::max(clock_us, limit_us);
            at_limit = true;
            done.notify_all();
            while (at_limit && !live) {
                idle.wait(big_lock);
            }
        }
    }
}

// Give up the processor. The caller has already said what it waits for.
void switch_away() {
    schedule();
    while (running != me) {
        me->turn.wait(big_lock);
    }
}

void wait_until(int64_t when) {
    me->ready = false;
    me->wake_at = when;
    switch_away();
}

int64_t deadline(TickType_t ticks) {
    return ticks == portMAX_DELAY ? NEVER : clock_us + int64_t(ticks) * 1000;
}

// A task that just became ready runs at once if it matters more.
void let_higher_priority_run() {
    if (!me) {
        return; // the command thread is not a task
    }
    sim_task *next = next_ready();
    if (next && next->priority > me->priority) {
        make_ready(me);
        switch_away();
    }
}
} // namespace

namespace sim {
void lock() {
    big_lock.lock();
}

void unlock() {
    big_lock.unlock();
}

int64_t now() {
    if (live && !running) {
        clock_us = std::max(clock_us, wall_clock_us());
    }
    return clock_us;
}

void spend(int64_t us) {
    clock_us += us;
}

void sleep_for(int64_t us) {
    wait_until(clock_us + us);
}

void run_for(int64_t us) {
    if (live) {
        idle.notify_all();
        return;
    }
    limit_us = clock_us + us;
    at_limit = false;
    idle.notify_all();
    while (!at_limit) {
        done.wait(big_lock);
    }
}

void run_live(double speed, bool skip_refreshes) {
    now();
    live = true;
    live_speed = speed;
    live_skips_refreshes = skip_refreshes;
    restart_wall_clock();
    at_limit = false;
    idle.notify_all();
}

void wake_up() {
    run_for(0);
}

void deep_sleep(std::function<bool()> wakes) {
    wakes_from_sleep = std::move(wakes);
    wait_until(NEVER);
    abort(); // waking is a reboot, so no task ever runs again
}

bool asleep() {
    return bool(wakes_from_sleep);
}

int64_t time_left() {
    return live ? 0 : std::max<int64_t>(0, limit_us - clock_us);
}
} // namespace sim

extern "C" {
int64_t esp_timer_get_time(void) {
    sim::spend(1); // so a loop that only watches the clock still ends
    return clock_us;
}

void esp_rom_delay_us(uint32_t us) {
    sim::spend(us);
}

BaseType_t xTaskCreate(TaskFunction_t run, const char *, uint32_t, void *arg, UBaseType_t priority,
                       TaskHandle_t *handle) {
    auto *task = new sim_task;
    task->priority = priority;
    make_ready(task);
    tasks.push_back(task);
    if (handle) {
        *handle = task;
    }
    std::thread([=] {
        big_lock.lock();
        me = task;
        if (!started) { // the first task to get here gets things going
            started = true;
            schedule();
        }
        while (running != me) {
            me->turn.wait(big_lock);
        }
        run(arg);
        me->ready = false;
        schedule();
        big_lock.unlock();
    }).detach();
    let_higher_priority_run();
    return pdPASS;
}

void vTaskDelay(TickType_t ticks) {
    wait_until(clock_us + int64_t(ticks) * 1000);
}

void vTaskSuspend(TaskHandle_t task) {
    if (task && task != me) {
        sim_log('E', "sim", "suspending another task is not simulated");
        abort();
    }
    wait_until(NEVER);
}

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait) {
    if (!me->notifications && wait) {
        me->waiting_for_notification = true;
        wait_until(deadline(wait));
    }
    uint32_t count = me->notifications;
    if (count) {
        me->notifications = clear ? 0 : count - 1;
    }
    return count;
}

BaseType_t xTaskNotifyGive(TaskHandle_t task) {
    ++task->notifications;
    if (task->waiting_for_notification) {
        make_ready(task);
        let_higher_priority_run();
    }
    return pdPASS;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    return new sim_semaphore{true};
}

SemaphoreHandle_t xSemaphoreCreateBinary(void) {
    return new sim_semaphore{false};
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t wait) {
    int64_t give_up = deadline(wait);
    while (!semaphore->available) {
        if (clock_us >= give_up) {
            return pdFALSE;
        }
        me->waiting_for = semaphore;
        wait_until(give_up);
    }
    semaphore->available = false;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore) {
    if (semaphore->available) {
        return pdFALSE;
    }
    semaphore->available = true;
    sim_task *next = nullptr;
    for (sim_task *task : tasks) {
        if (task->waiting_for == semaphore && (!next || task->priority > next->priority)) {
            next = task;
        }
    }
    if (next) {
        make_ready(next);
        let_higher_priority_run();
    }
    return pdTRUE;
}
}
