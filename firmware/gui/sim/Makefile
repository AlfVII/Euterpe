# Simulador de PC de la interfaz (sin ventana): pinta las pantallas en shots/*.png
#   make        compila y genera las capturas (y shots/hoja.png con todas)
LVGL = ../../lib/lvgl
SRCS = main.c ../ui/ui.c ../fake/fake_model.c $(wildcard ../fonts/*.c) $(shell find $(LVGL)/src -name '*.c')
OBJS = $(patsubst %.c,build/%.o,$(subst ../,up/,$(SRCS)))
CFLAGS = -O1 -g -I.. -I$(LVGL) -I$(LVGL)/include -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
         -Wall -Wno-unused-function -MMD

all: shots

euterpe_sim: $(OBJS)
	$(CC) $(OBJS) -lm -o $@

build/up/%.o: ../%.c ../lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
build/up/up/%.o: ../../%.c ../lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
build/%.o: %.c ../lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

shots: euterpe_sim
	@mkdir -p shots
	./euterpe_sim shots
	python3 png.py shots

clean:
	rm -rf build euterpe_sim shots

-include $(shell find build -name '*.d' 2>/dev/null)
.PHONY: all shots clean
