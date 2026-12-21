Fuentes de la interfaz (generadas con lv_font_conv 1.5.3, 4 bpp):
- Noto Sans Regular/Bold (OFL): ASCII + Latin-1 (acentos, ñ, ¿¡) + comillas, guiones, puntos suspensivos.
- DejaVu Sans (licencia libre Bitstream Vera/DejaVu): ♡ ♥ ★ ♪.
- Iconos (play, bluetooth, ...): caen a las Montserrat de LVGL (fallback), que incluyen LV_SYMBOL_*.
Regenerar: ver la orden en la historia de git o firmware/gui/Makefile (objetivo fonts).
- Iconos: Font Awesome 5 Free (SIL OFL 1.1), solo los LV_SYMBOL_* que usa ui.c (sym_12/14/16/22); las Noto caen a ellas.
Todas sin comprimir (--no-compress): ocupan algo mas de flash pero se dibujan bastante mas rapido.
La orden exacta de cada fuente esta en la cabecera del .c ("Opts:").
