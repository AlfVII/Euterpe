# 🎶 Euterpe — reproductor MP3 Bluetooth (proyecto de Navidad)

*Euterpe, la musa de la música, «la que alegra».*

![Montado, vista frontal](renders/04_montado_frente.png)

Reproductor de música para cascos Bluetooth, 90 × 60 × 19 mm con carcasa, pantalla táctil de 2,8".

**Estado: RUTADA (4 capas) y lista para JLCPCB.** ERC 0 · DRC 0 errores · 0 conexiones pendientes · esquema = PCB. Simulación SPICE de los subcircuitos OK. Revisión de esquema frente a hojas de datos aplicada.

## Arquitectura
| Bloque | Pieza | LCSC |
|---|---|---|
| MCU | STM32F412RET6 (100 MHz, USB, SDIO, I2S) | C89374 |
| Bluetooth | ESP32-WROOM-32E (A2DP hacia los cascos) | C701341 |
| Memoria | microSD interna 32-128 GB (Molex 104031-0811) | C585350 |
| Cargador | BQ24075 (USB-C, ~450 mA, power-path) | C15464 |
| 3,3 V | TPS63031 buck-boost | C15516 |
| USB | USB-C HRO TYPE-C-31-M-12 + USBLC6 | C165948 / C7519 |
| Pantalla | 2,8" IPS 240×320 ST7789V (SPI) + táctil capacitivo GT911 (I2C), FPC 18p + 6p a 0,5 mm (conectores Hirose FH12) | C506792 / C202118 |
| Batería | EEMB LP603449 (3,7 V 1100 mAh, 51 × 34,5 × 6,3 mm, PCM, JST PH 2.0), Amazon B08FD39Y5R. Hueco de la carcasa 52,4 × 36 mm (también vale una 603450/503450 genérica) | (aparte) |

Audio: STM32 lee el MP3 de la microSD → lo decodifica → I2S → ESP32 → Bluetooth → cascos.

## Botones (canto superior, de izquierda a derecha visto de frente)
- **−** (menta) = bajar volumen · **+** (amarillo) = subir volumen (el signo va en relieve, se encuentra al tacto)
- **Encendido** (fucsia, el botón más largo) = como un móvil:
  - apagado + pulsar → se enciende
  - pulsación corta → apaga/enciende SOLO la pantalla (la música sigue sonando)
  - pulsación larga (~3 s) → apagado total
- Con el USB-C enchufado la placa está siempre alimentada (para cargar y programar).

## Primera programación (SIN soldar nada)
1. Enchufar el USB-C (la placa se enciende sola).
2. Con un clip, por los agujeritos de la tapa trasera: **mantener BOOT, pulsar y soltar RESET, soltar BOOT**.
3. El STM32 aparece como "STM32 BOOTLOADER" (DFU). Programar con STM32CubeProgrammer (USB).
4. El ESP32 se programa luego a través del STM32 (modo puente) por el mismo USB-C.
- Plan B: Tag-Connect TC2030 J6 (SWD con ST-Link) y J7 (UART del ESP32), solo pads, sin soldar.

## Fabricación en JLCPCB
Archivos en `fabricacion/`:
| Archivo | Para qué |
|---|---|
| `Euterpe_gerbers.zip` | Gerber + taladros → subir en *PCB Quote* |
| `BOM_JLCPCB.csv` | lista de materiales (todas las piezas con código LCSC y stock) |
| `CPL_JLCPCB.csv` | posiciones de montaje |

Opciones del pedido: **4 capas, 1,6 mm, 84 × 54 mm**, acabado HASL sin plomo o ENIG, **PCB Assembly → Standard (obligatorio: el ESP32-WROOM-32E solo se monta en Standard), cara TOP**, 5 unidades. Raíles de borde: **solo en los lados cortos (izquierdo/derecho)**; el USB-C (J1) sobresale 1,1 mm del borde largo inferior y los botones laterales están a ras del borde largo superior, así que no puede haber raíl en los bordes largos. Si la web no deja elegir, indicarlo en las observaciones del pedido.
Pila de capas: F.Cu señales · In1 **plano GND** · In2 **plano 3V3** · B.Cu señales (estándar JLC04161H-7628 vale).
- Reglas usadas (dentro de lo estándar de JLCPCB): pista ≥ 0,2 mm (potencia 0,3–0,35), separación ≥ 0,18 mm, vía 0,45/0,25 mm, cobre a ≥ 0,3 mm del borde.
- **Orientación ya corregida en el CPL**: `scripts/check_jlc_rotation.py` compara cada huella KiCad con la huella real de JLCPCB (EasyEDA, por código LCSC, caché en `scripts/jlc_footprints/`), calcula giro y desplazamiento de origen, reescribe el CPL y verifica pad a pad (peor desviación 0,26 mm, ESP32 por longitud de pad). Corregidos 18: U1 −90°, U3 (ESP32) +90° y 3,7 mm, U6 −90°, J4/J9/J5 180°, J1 (USB‑C) 1,57 mm, Q1/D1/D4/L1/Y2 180°, J2/J3/J8 <0,25 mm. Aun así, echar un vistazo final a la vista previa de JLCPCB (punto de pin 1 de U1/U3/U4/U5/U6) antes de pagar.
- J3/J4 y J8/J9 son la misma pantalla con los pines en orden normal y espejo: se montan los cuatro y se enchufa el flex en la pareja que coincida (por si el pin 1 del flex viene al revés). Ver nota abajo.
- La pantalla, la batería y la microSD van aparte y se montan a mano (pantalla con cinta de doble cara; su flex pasa por la ranura de la PCB).
- Comprobar la **polaridad de la batería** antes de enchufarla: cable rojo al **+** serigrafiado junto a J2 (los JST PH de estas baterías vienen de las dos formas).

### Rutado (reproducible)
`scripts/route.py` → reglas y clases de red, planos GND/3V3, lazo del TPS63031 trazado a mano, vías a plano junto a cada pad, Freerouting (sin ventanas y con límite de tiempo), importación y remates (`fanout.py`, `close_gaps.py`).

## Carcasa (impresión 3D, `carcasa_stl/`)
| Archivo | Color sugerido | Orientación |
|---|---|---|
| 1_tapa_frontal_GRIS_METAL.stl | gris metal | ya viene cara abajo |
| 2_tapa_trasera_VERDE.stl | verde oscuro | ya viene cara abajo |
| 3/4/5_boton_*.stl | gris oscuro | planos |
| 6_mascara_GRIS_PLATA_pegar_detras.stl | plata | plana; se pega en el rebaje de la trasera |

Estilo «armadura» (máscara de metal remachada y capucha grabada). La versión anterior lila/rosa con corazones y estrellas
se genera con `CARCASA=kawaii python scripts/gen_case.py`.
PLA, capa 0,2 mm, 3 perímetros. Cierre con 2 tornillos M2 × 16 autorroscantes por detrás.
La ventana con forma de corazón del LED de carga se puede rellenar con PLA transparente.

## Imágenes
| | |
|---|---|
| ![](renders/01_pcb_cara_componentes.png) | ![](renders/02_pcb_cara_pantalla.png) |
| ![](renders/05_montado_iso_frente.png) | ![](renders/09_montado_iso_trasera.png) |
| ![](renders/08_despiece.png) | ![](renders/10_canto_superior_botones.png) |

Esquema en PDF: [Esquema_Euterpe.pdf](Esquema_Euterpe.pdf)

## Regenerar todo
```
python scripts/gen_sch.py   # esquema
python scripts/route.py all # PCB: colocación (gen_pcb) + rutado completo (~1-2 h)
python scripts/fab_jlcpcb.py   # Gerber, BOM y CPL en fabricacion/
python scripts/gen_models.py; python scripts/gen_case.py   # modelos 3D y carcasa
python scripts/render_all.py   # imágenes en renders/
```
Los scripts usan el Python de KiCad 9 (+ `manifold3d` y `numpy` para la carcasa).
**OJO:** `gen_pcb.py` y `route.py prepare/all` reescriben la PCB y borran el rutado. La placa rutada buena está también en `rutado/Euterpe_FINAL_rutado.kicad_pcb`.
