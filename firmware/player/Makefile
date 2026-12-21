# Euterpe - reproductor (STM32F412).   make / make flash (sin botones, como test_pantalla)
LVGL = ../lib/lvgl
GUI = ../gui
COMMON = ../common
SRCS = main.c lcd.c touch.c $(COMMON)/board.c $(COMMON)/usb_dfu_rt.c $(GUI)/ui/ui.c $(GUI)/fake/fake_model.c \
       $(wildcard $(GUI)/fonts/*.c) $(shell find $(LVGL)/src -name '*.c')
OBJS = $(patsubst %.c,build/%.o,$(subst ../,up/,$(SRCS)))
CC = arm-none-eabi-gcc
ARCH = -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
CFLAGS = $(ARCH) -O2 -g -Wall -Wno-unused-function -ffunction-sections -fdata-sections -MMD \
         -I. -I$(COMMON) -I$(GUI) -I$(LVGL) -I$(LVGL)/include -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE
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

clean:
	rm -rf build player.elf player.bin player.map

-include $(shell find build -name '*.d' 2>/dev/null)
.PHONY: flash clean
