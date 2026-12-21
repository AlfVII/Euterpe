# Simulador de PC de la interfaz
#   make           sin ventana: pinta las pantallas en shots/*.png (y shots/hoja.png con todas)
#   make ventana   emulador con ventana, se maneja con el ratón (ZOOM=1..4, por defecto 2)
LVGL = ../../lib/lvgl
COMUN = ../ui/ui.c ../fake/fake_model.c $(wildcard ../fonts/*.c) $(shell find $(LVGL)/src -name '*.c')
obj = $(patsubst %.c,build/%.o,$(subst ../,up/,$(1)))
OBJS = $(call obj,main.c $(COMUN))
OBJS_V = $(call obj,ventana.c $(COMUN))
ZOOM ?= 2
CFLAGS = -O1 -g -I.. -I$(LVGL) -I$(LVGL)/include -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
         -Wall -Wno-unused-function -MMD

all: shots

euterpe_sim: $(OBJS)
	@echo "  enlazando $@"
	@$(CC) $(OBJS) -lm -o $@

euterpe_ventana: $(OBJS_V)
	@echo "  enlazando $@"
	@$(CC) $(OBJS_V) -lX11 -lm -o $@

ventana: euterpe_ventana
	./euterpe_ventana $(ZOOM)

build/up/%.o: ../%.c ../lv_conf.h
	@mkdir -p $(dir $@)
	@echo "  compilando $<"
	@$(CC) $(CFLAGS) -c $< -o $@
build/up/up/%.o: ../../%.c ../lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
build/%.o: %.c ../lv_conf.h
	@mkdir -p $(dir $@)
	@echo "  compilando $<"
	@$(CC) $(CFLAGS) -c $< -o $@

shots: euterpe_sim
	@mkdir -p shots
	./euterpe_sim shots
	python3 png.py shots

clean:
	rm -rf build euterpe_sim euterpe_ventana shots

-include $(shell find build -name '*.d' 2>/dev/null)
.PHONY: all shots ventana clean
