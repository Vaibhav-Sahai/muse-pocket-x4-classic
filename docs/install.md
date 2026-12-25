# Install, pair and recover

This guide covers the **Xteink X4 Classic** (the X4 V2) with **CrossPoint
2.0.0 x4c** installed first. The X4 Pro, ordinary X4 and X3 are different
devices.
Get CrossPoint and its current installation instructions from the
[official installer](https://crosspointreader.com), selecting the
**X4 Classic / x4c** build.

Never install this image on another reader: the wiring, panel probe and pinned
recovery image all differ.

Keep the reader charged during updates. Use the [private app image you built](build.md),
not a bootloader, partition table, merged flash image or someone else's binary.
Leave the bootloader, partition table, eFuses, stock calibration and pairing
storage alone.

## Copy the file to microSD

Either copy the private `.bin` directly onto the microSD card, or use CrossPoint:

1. Open **File Transfer → Join Network** on the reader.
2. Join a Wi-Fi network your computer can also reach.
3. Open the URL shown on the reader in your browser. Use that actual address;
   it changes between networks and devices.
4. Upload your private `.bin` into the card's root directory.
5. Download it back and compare its size and SHA256 with the packager's output.

For agents using the file-transfer API, see [AGENTS.md](../AGENTS.md). Do not
overwrite an existing file; use a new name instead.

## Install from the reader

1. Leave File Transfer.
2. Open **Settings → System → SD Card Firmware Update**.
3. Select the exact private `.bin` you just verified and confirm.
4. Let the update finish without turning the reader off.

CrossPoint writes the inactive firmware slot. Its own application stays in the
other slot. Muse Pocket does not replace the reader's bootloader or partition
table, and it keeps existing pairing and Wi-Fi storage.

On first boot, press **Back** to open Muse Pocket Settings. The recovery row
should say **Return to CrossPoint**. If it says **CrossPoint not verified**, stop
and check the installed version and build: this firmware deliberately confirms
only the exact official CrossPoint 2.0.0 x4c image. Do not bypass the check.
A new image whose local startup check fails can return to CrossPoint after five
minutes. Initial Muse pairing does not need to finish within that time.

## Pair with your Muse

1. Open the Muse app and enable **Developer mode** in its device settings.
2. Use **Add gadget** and select the reader's `MuseGadget…Pocket` advertisement.
3. Follow the app's community-device pairing flow. Review the access it grants
   to the device; pair only firmware you trust.
4. When the reader asks, press **Side Left** to confirm the physical device. An
   arrow on the screen points at it.
5. Select your Wi-Fi network and complete setup.

![Muse app screenshots showing access confirmation, Wi-Fi selection and a request to update the Muse Pocket character and status](images/muse-pocket-pairing-and-updates.jpg)

Once connected, the name comes from your paired Muse. The reader asks that Muse
to send its character and a status caption. If only the default character appears,
see [display troubleshooting](usage.md#troubleshooting).

## Return to CrossPoint

In Muse Pocket Settings, select **Return to CrossPoint** and hold **Confirm for
3 seconds**, or hold **Back for 3 seconds** on the main screen. For the startup
recovery path, hold **Side Right while starting** the reader; keep it held for at least 1.2 seconds.

Recovery checks the other firmware slot against this exact official image:

- Version: CrossPoint 2.0.0, x4c.
- Length: `5364592` bytes.
- SHA256: `4e33ec8fa161f43715d420ec76bf5aac9b5e6560bd2339a1c48ca88fb157a816`.

If you update CrossPoint on the reader, the pinned image changes with it:
Muse Pocket must be rebuilt with the new pin and reinstalled, or recovery
verification fails closed with "CrossPoint not verified".

It does not rely on a generic application name or switch to an unknown slot.
The startup path runs before Muse's network, storage and display setup, so it can
work when those fail. It still needs the pinned CrossPoint image to be present.

To update or reinstall Muse Pocket later, return to CrossPoint and repeat the
SD-card process. **Do not install another firmware over the recovery slot from
inside Muse Pocket.** Its remote firmware updater is disabled for this reason.

The return path preserves CrossPoint, not a separate backup of the factory Xteink
firmware. Use official Xteink/CrossPoint recovery instructions if you need stock
firmware again. Hardware recovery may require the magnetic USB adapter.
