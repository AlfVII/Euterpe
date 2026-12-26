# Euterpe - reproductor (STM32F412).   make / make flash (sin botones, como test_pantalla)
LVGL = ../lib/lvgl
GUI = ../gui
COMMON = ../common
SRCS = main.c lcd.c touch.c model_board.c bt.c library.c power.c diag.c $(COMMON)/board.c $(COMMON)/usb_dfu_rt.c $(COMMON)/usb_msc.c \
       $(COMMON)/sd.c $(COMMON)/fat.c $(GUI)/ui/ui.c \
       $(wildcard $(GUI)/fonts/*.c) $(shell find $(LVGL)/src -name '*.c')
OBJS = $(patsubst %.c,build/%.o,$(subst ../,up/,$(SRCS)))
CC = arm-none-eabi-gcc
ARCH = -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
CFLAGS = $(ARCH) -O2 -g -Wall -Wno-unused-function -ffunction-sections -fdata-sections -MMD \
         -I. -I$(COMMON) -I$(GUI) -I$(LVGL) -I$(LVGL)/include -DUSB_MSC -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE
LDFLAGS = $(ARCH) -T $(COMMON)/stm32f412re.ld -Wl,--gc-sections -Wl,-Map=player.map --specs=nano.specs --specs=nosys.specs

player.bin: player.elf
	arm-none-eabi-objcopy -O binary $< $@
	arm-none-eabi-size $<

player.elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) -lm -o $@

build/%.o: %.c $(GUI)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
build/up/%.o: ../%.c $(GUI)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
build/up/up/%.o: ../../%.c $(GUI)/lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

flash: player.bin
	../test_pantalla/flash.sh player.bin

# resumen del arranque (microSD, biblioteca, bateria) guardado en flash por diag.c
diag:
	rm -f diag.bin
	lsusb | grep -qi 1209:0001 && dfu-util -d 1209:0001 -e >/dev/null 2>&1; for i in $$(seq 60); do lsusb | grep -qi 0483:df11 && break; sleep 0.5; done; sleep 1
	dfu-util -a 0 -d 0483:df11 -s 0x08060000:1024:leave -U diag.bin
	python3 diag.py diag.bin

clean:
	rm -rf build player.elf player.bin player.map diag.bin

-include $(shell find build -name '*.d' 2>/dev/null)
.PHONY: flash clean diag
