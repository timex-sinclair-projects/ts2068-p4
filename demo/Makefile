# The showcase demo for the video (docs/video/script.md): showcase.tap, a
# BASIC loader and the code, for the TS-Pico's card or any TS2068; and the
# hi-color tutorial's example, rainbow.tap.
#   make -C demo            needs sjasmplus and zmakebas

all: showcase.tap rainbow.tap

showcase.tap: showcase.asm showcase.bas
	rm -f showcase-code.tap
	sjasmplus --nologo showcase.asm
	zmakebas -a 10 -n showcase -o loader.tap showcase.bas
	cat loader.tap showcase-code.tap > showcase.tap
	rm loader.tap showcase-code.tap

# The hi-color bars on their own, for the tutorial (blog/hicolor-rainbow)
rainbow.tap: rainbow.asm rainbow.bas
	rm -f rainbow-code.tap
	sjasmplus --nologo rainbow.asm
	zmakebas -a 10 -n rainbow -o rainbow-loader.tap rainbow.bas
	cat rainbow-loader.tap rainbow-code.tap > rainbow.tap
	rm rainbow-loader.tap rainbow-code.tap

clean:
	rm -f showcase.tap showcase.bin showcase-auto.bin showcase-code.tap loader.tap
	rm -f rainbow.tap rainbow.bin rainbow-code.tap rainbow-loader.tap

# The same, playing itself, for the video's capture (docs/video/script.md)
autoplay: showcase-auto.bin
showcase-auto.bin: showcase.asm
	sjasmplus --nologo -DAUTOPLAY showcase.asm
	mv showcase.bin showcase-auto.bin
	rm -f showcase-code.tap
