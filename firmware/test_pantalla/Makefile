# Firmware de prueba de Euterpe.  make            -> compila test.bin
#                                 make flash      -> graba por USB-DFU sin botones (ver flash.sh)
#                                 make informe    -> lee el informe guardado en flash
CC = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
CFLAGS = -mcpu=cortex-m4 -mthumb -Os -Wall -ffreestanding -ffunction-sections -fdata-sections -g
LDFLAGS = -nostdlib -T ../common/stm32f412re.ld -Wl,--gc-sections -Wl,-Map=test.map -lgcc

test.bin: test.elf
	$(OBJCOPY) -O binary $< $@
	arm-none-eabi-size $<

test.elf: main.c ../common/usb_dfu_rt.c ../common/stm32f412re.ld
	$(CC) $(CFLAGS) main.c ../common/usb_dfu_rt.c $(LDFLAGS) -o $@

flash: test.bin
	./flash.sh test.bin

informe:
	rm -f informe.bin
	lsusb | grep -qi 1209:0001 && dfu-util -d 1209:0001 -e >/dev/null 2>&1; for i in $$(seq 60); do lsusb | grep -qi 0483:df11 && break; sleep 0.5; done; sleep 1
	dfu-util -a 0 -d 0483:df11 -s 0x08060000:256:leave -U informe.bin
	python3 informe.py informe.bin

clean:
	rm -f test.elf test.bin test.map informe.bin
