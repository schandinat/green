Headless check used for v2: fakesdl.c is a tiny stand-in for SDL 1.2 (scripted key presses, dumps the
screen on "mark"). Cross-compile it as libSDL-1.2.so.0, run the stock Onion green and this build under
qemu-arm with the device's libs, then compare the frames pixel by pixel (ImageMagick `compare -metric AE`).
