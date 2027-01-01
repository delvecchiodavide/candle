# Candle

Blow-out candle firmware for the SpotPear Ball 1.28" (ESP32-S3, 16 MB flash, 8 MB PSRAM),
written from scratch.

The round screen shows a candle on a cupcake: blow on it and it goes out, with confetti and
the "Happy Birthday" melody. The Boot button lights it again.

No Wi-Fi and no Bluetooth. The microphone is only used to measure the blow: the audio is
never stored.

## Build and flash

Requires ESP-IDF 5.5 (tested with 5.5.7). Your port may have a different name.

    . ~/esp/esp-idf/export.sh
    idf.py build
    idf.py -p /dev/cu.usbmodem1101 flash

Flashing replaces the firmware currently on the Ball: back up the original first.

After 5 minutes without use the Ball turns off and also disappears from USB: press Boot to
wake it. If the port still does not show up, hold Boot while plugging in the cable.

## Calibrating the blow

`idf.py -DTRACE=1 build flash monitor` prints loudness, low-frequency share, periodicity and
blow strength (never the audio). To go back to the normal build: `-DTRACE=0`.

- Loudness thresholds: `BLOW_DB_MIN` and `BLOW_DB_MAX` in `main/blow.h`
- How long it takes: `HEAT_LOSS` in `main/scene.c` (higher = goes out sooner)

## Song

Synthesized in `main/song.c` (notes and tempo). Volume: `VOLUME` in `main/audio.c`, each step
is half a decibel, maximum `0xBF`. With `-DTRACE=1` it plays on its own 3 seconds after boot.

## Tests on the computer

    clang -O2 -o /tmp/sim test/sim.c main/scene.c main/blow.c -lm && /tmp/sim preview.bmp
    clang -O2 -o /tmp/song test/song_test.c main/song.c -lm && /tmp/song song.wav

## References

The register values for the display (GC9A01) and the audio codec (ES8311) come from
Espressif's drivers, esp-bsp, Apache 2.0 license.

## License

MIT, see [LICENSE](LICENSE). The register values taken from Espressif's drivers remain under
the Apache 2.0 license.
