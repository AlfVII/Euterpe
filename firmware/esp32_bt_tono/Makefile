# ESP32 (WROOM-32E, 4 MB): Bluetooth (A2DP) y decodificador MP3 del reproductor.  Se graba a traves del STM32 (puente USB <-> UART0 en
# /dev/ttyACM0; DTR/RTS mueven EN/IO0), asi que el firmware de prueba del STM32 tiene que estar corriendo.
#   make          compilar          make upload     grabar          make monitor    ver lo que imprime
ACLI ?= $(HOME)/.local/bin/arduino-cli
FQBN = esp32:esp32:esp32:PartitionScheme=huge_app,UploadSpeed=460800
PORT ?= /dev/ttyACM0

build:
	$(ACLI) compile --fqbn $(FQBN) --output-dir build .

upload: build
	$(ACLI) upload --fqbn $(FQBN) -p $(PORT) --input-dir build .

monitor:
	python3 monitor.py

.PHONY: build upload monitor
