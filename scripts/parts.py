# -*- coding: utf-8 -*-
"""Lista de componentes, conexiones (netlist), colocacion y numeros LCSC/JLCPCB del Reproductor MP3 Bluetooth.

Coordenadas en mm VISTAS DESDE LA PANTALLA (frente del aparato), origen esquina sup-izq de la PCB 84x54.
side: 'C' = cara de componentes (montada por JLCPCB, la de detras, hacia la bateria)
      'D' = cara de la pantalla (no lleva componentes SMD: montaje JLC "Economic" a una sola cara).
El generador espeja X para la cara de componentes (en KiCad sera la cara TOP).
pos = centro del rectangulo que ocupa la huella; dir = hacia donde mira la abertura/antena (vista frontal)."""

BOARD_W, BOARD_H = 84.0, 54.0

R0402 = "Resistor_SMD:R_0402_1005Metric"
C0402 = "Capacitor_SMD:C_0402_1005Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"
C0805 = "Capacitor_SMD:C_0805_2012Metric"

# pasivos -> LCSC (verificados con la skill lcsc; B = Basic sin recargo en JLCPCB)
LCSC_PASSIVE = {
    ('R', '10'): 'C25077', ('R', '22'): 'C25092', ('R', '1k'): 'C11702', ('R', '2k'): 'C4109',
    ('R', '4.7k'): 'C25900', ('R', '5.1k'): 'C25905', ('R', '10k'): 'C25744', ('R', '100k'): 'C25741', ('R', '1M'): 'C26083', ('R', '1.5k'): 'C25867', ('R', '0'): 'C17168',
    ('C', '10p'): 'C32949', ('C', '33p'): 'C1562', ('C', '100n'): 'C1525', ('C', '1u'): 'C52923', ('C', '1u/0603'): 'C15849',
    ('C', '2.2u'): 'C23630', ('C', '4.7u'): 'C19666', ('C', '10u'): 'C15850', ('C', '22u'): 'C45783',
}

P = []

def part(ref, value, sym, fp, nets, pos, side='C', rot=0, lcsc='', mpn='', group='', dir=None, keypads=None, desc=''):
    P.append(dict(ref=ref, value=value, sym=sym, fp=fp, nets=nets, pos=pos, side=side, rot=rot, lcsc=lcsc,
                  mpn=mpn, group=group, dir=dir, keypads=keypads, desc=desc))

def R(ref, val, a, b, pos, rot=0, group='', desc=''):
    part(ref, val, "Device:R", R0402, {'1': a, '2': b}, pos, 'C', rot, lcsc=LCSC_PASSIVE[('R', val)], group=group, desc=desc)

def C(ref, val, a, b, pos, fp=C0402, rot=0, group=''):
    key = val + ('/0603' if (val == '1u' and fp == C0603) else '')
    part(ref, val, "Device:C", fp, {'1': a, '2': b}, pos, 'C', rot, lcsc=LCSC_PASSIVE[('C', key)], group=group)

# ================================================================ MCU STM32F412RET6
mcu = {
 '1':'3V3','2':None,'3':'LSE_IN','4':'LSE_OUT','5':'HSE_IN','6':'HSE_OUT','7':'NRST','8':'ESP_EN',
 '9':'ESP_BOOT','10':'PWR_HOLD','11':'VOL_UP','12':'GND','13':'3V3','14':'BTN_SENSE','15':'VBAT_SENSE',
 '16':'ESP_RXD','17':'ESP_TXD','18':'GND','19':'3V3','20':'LCD_CS','21':'LCD_SCK','22':'LCD_MISO',
 '23':'LCD_MOSI','24':'LCD_DC','25':'LCD_RST','26':None,'27':'CHG_SENSE','28':'BOOT1','29':'I2S_BCK',
 '30':'VCAP1','31':'GND','32':'3V3','33':'I2S_WS','34':'PGOOD_SENSE','35':None,'36':'I2S_SD','37':'VOL_DN',
 '38':'ESP_STATUS','39':'SD_D0','40':'SD_D1','41':'LCD_BL_PWM','42':'VBUS_SENSE','43':'USART1_RX','44':'USB_DN',
 '45':'USB_DP','46':'SWDIO','47':'GND','48':'3V3','49':'SWCLK','50':None,'51':'SD_D2','52':'SD_D3',
 '53':'SD_CLK_MCU','54':'SD_CMD','55':'SWO','56':'TP_RST','57':'TP_INT','58':'I2C_SCL','59':'I2C_SDA',
 '60':'BOOT0','61':None,'62':None,'63':'GND','64':'3V3'}
part('U1', 'STM32F412RET6', 'MCU_ST_STM32F4:STM32F412RETx', 'Package_QFP:LQFP-64_10x10mm_P0.5mm',
     mcu, (38, 26), lcsc='C89374', mpn='STM32F412RET6', group='MCU',
     desc='Cortex-M4F 100 MHz, 512 KB Flash, 256 KB RAM, USB FS (DFU), SDIO, I2S')
C('C10', '100n', '3V3', 'GND', (33.0, 18.6), group='MCU')
C('C11', '100n', '3V3', 'GND', (35.0, 18.6), group='MCU')
C('C12', '100n', '3V3', 'GND', (37.0, 18.6), group='MCU')
C('C13', '100n', '3V3', 'GND', (39.0, 18.6), group='MCU')
C('C14', '100n', '3V3', 'GND', (41.0, 18.6), group='MCU')
C('C15', '4.7u', '3V3', 'GND', (43.6, 17.8), fp=C0603, group='MCU')
C('C16', '1u', '3V3', 'GND', (33.0, 33.6), fp=C0603, group='MCU')      # VDDA
C('C17', '100n', '3V3', 'GND', (35.4, 33.6), group='MCU')            # VDDA
C('C18', '4.7u', 'VCAP1', 'GND', (38.2, 33.8), fp=C0603, group='MCU')
C('C21', '100n', 'NRST', 'GND', (40.7, 33.6), group='MCU')
R('R17', '10k', 'BOOT0', 'GND', (42.6, 33.6), group='MCU')
R('R14', '10k', 'BOOT1', 'GND', (44.5, 33.6), group='MCU')
part('Y1', '12MHz', 'Device:Crystal_GND24', 'Crystal:Crystal_SMD_3225-4Pin_3.2x2.5mm',
     {'1': 'HSE_IN', '2': 'GND', '3': 'HSE_OUT', '4': 'GND'}, (29.0, 22.0), lcsc='C9002', mpn='X322512MSB4SI', group='MCU')
C('C22', '33p', 'HSE_IN', 'GND', (29.4, 19.6), group='MCU')   # cristal de 20 pF de carga
C('C23', '33p', 'HSE_OUT', 'GND', (29.4, 24.4), group='MCU')
part('Y2', '32.768kHz', 'Device:Crystal', 'Crystal:Crystal_SMD_3215-2Pin_3.2x1.5mm',
     {'1': 'LSE_IN', '2': 'LSE_OUT'}, (29.0, 28.4), lcsc='C94674', mpn='X1A0001410001 (7 pF)', group='MCU')
C('C24', '10p', 'LSE_IN', 'GND', (29.4, 26.4), group='MCU')
C('C25', '10p', 'LSE_OUT', 'GND', (29.4, 30.4), group='MCU')
part('SW2', 'RESET', 'Switch:SW_Push', 'Button_Switch_SMD:SW_SPST_PTS810', {'1': 'NRST', '2': 'GND'},
     (8.0, 44.0), lcsc='C221895', mpn='PTS810SJG250SMTRLFS', group='UI', desc='Reset interno (agujerito trasero)')
part('SW3', 'BOOT', 'Switch:SW_Push', 'Button_Switch_SMD:SW_SPST_PTS810', {'1': '3V3', '2': 'BOOT0'},
     (15.0, 44.0), lcsc='C221895', mpn='PTS810SJG250SMTRLFS', group='UI', desc='Modo programacion USB-DFU (mantener + reset)')
# programacion SIN SOLDAR: Tag-Connect TC2030-NL (solo pads, cable con agujas a presion)
TC = 'Connector:Tag-Connect_TC2030-IDC-NL_2x03_P1.27mm_Vertical'
part('J6', 'SWD STM32', 'Connector_Generic:Conn_02x03_Odd_Even', TC,
     {'1': '3V3', '2': 'SWDIO', '3': 'NRST', '4': 'SWCLK', '5': 'GND', '6': 'SWO'}, (11.0, 49.8), group='MCU',
     desc='Tag-Connect TC2030-CTX (pinout ARM SWD estandar). Plan B si falla el DFU por USB')
part('J7', 'UART ESP32', 'Connector_Generic:Conn_02x03_Odd_Even', TC,
     {'1': '3V3', '2': 'ESP_TXD', '3': 'ESP_EN', '4': 'ESP_RXD', '5': 'GND', '6': 'ESP_BOOT'}, (22.0, 49.8), group='BT',
     desc='Tag-Connect TC2030 para flashear el ESP32 por UART (plan B; normal: puente via STM32 por USB-C)')

# ================================================================ microSD interna (32-128 GB)
part('J5', 'microSD', 'Connector:Micro_SD_Card_Det2', 'Connector_Card:microSD_HC_Molex_104031-0811',
     {'1': 'SD_D2', '2': 'SD_D3', '3': 'SD_CMD', '4': '3V3', '5': 'SD_CLK', '6': 'GND', '7': 'SD_D0', '8': 'SD_D1',
      '9': None, '10': None, '11': 'GND'},
     (55.0, 25.0), lcsc='C585350', mpn='Molex 104031-0811', group='MEM', dir='-y', keypads='1-8',
     desc='Tarjeta microSD interna (se mete con la carcasa abierta)')
R('R19', '22', 'SD_CLK_MCU', 'SD_CLK', (46.6, 21.6), group='MEM')
for i, (n, x) in enumerate([('SD_CMD', 46.4), ('SD_D0', 46.4), ('SD_D1', 46.4), ('SD_D2', 46.4), ('SD_D3', 46.4)]):
    R(f'R{20+i}', '10k', n, '3V3', (46.6, 23.0 + 1.3 * i), group='MEM')
C('C29', '10u', '3V3', 'GND', (63.6, 30.0), fp=C0805, rot=90, group='MEM')
C('C30', '100n', '3V3', 'GND', (61.6, 33.4), group='MEM')

# ================================================================ Bluetooth (ESP32, A2DP source)
esp = {'1':'GND','15':'GND','38':'GND','39':'GND','2':'3V3','3':'ESP_EN','25':'ESP_BOOT','34':'ESP_RXD',
       '35':'ESP_TXD','10':'I2S_WS','11':'I2S_BCK','9':'I2S_SD','26':'ESP_STATUS'}
for n in ['4','5','6','7','8','12','13','14','16','17','18','19','20','21','22','23','24','27','28','29','30','31','32','33','36','37']:
    esp[n] = None
part('U3', 'ESP32-WROOM-32E', 'RF_Module:ESP32-WROOM-32E', 'RF_Module:ESP32-WROOM-32E', esp, (13.4, 10.6),
     lcsc='C701341', mpn='ESP32-WROOM-32E-N4', group='BT', dir='-x', keypads='num',
     desc='Bluetooth clasico A2DP: envia la musica a los cascos')
R('R26', '10k', 'ESP_EN', '3V3', (28.4, 3.6), group='BT')
C('C32', '1u', 'ESP_EN', 'GND', (28.4, 5.6), group='BT')
R('R27', '10k', 'ESP_BOOT', '3V3', (28.4, 7.6), group='BT')
C('C33', '10u', '3V3', 'GND', (28.6, 10.4), fp=C0805, group='BT')
C('C34', '100n', '3V3', 'GND', (28.4, 13.2), group='BT')

# ================================================================ USB-C + ESD
part('J1', 'USB-C', 'Connector:USB_C_Receptacle_USB2.0_16P', 'Connector_USB:USB_C_Receptacle_HRO_TYPE-C-31-M-12',
     {'A4':'VBUS','A9':'VBUS','B4':'VBUS','B9':'VBUS','A1':'GND','A12':'GND','B1':'GND','B12':'GND','S1':'GND',
      'A5':'CC1','B5':'CC2','A6':'USB_DP','B6':'USB_DP','A7':'USB_DN','B7':'USB_DN','A8':None,'B8':None},
     (60.0, 50.4), lcsc='C165948', mpn='HRO TYPE-C-31-M-12', group='PWR', dir='+y', keypads='alpha',
     desc='USB-C: carga + MP3 (USB MSC) + programacion (DFU)')
R('R1', '5.1k', 'CC1', 'GND', (66.6, 46.8), group='PWR')
R('R2', '5.1k', 'CC2', 'GND', (66.6, 48.4), group='PWR')
R('R33', '10k', 'VBUS', 'VBUS_SENSE', (66.6, 45.2), group='PWR', desc='deteccion USB en PA9 (OTG_FS_VBUS, bootloader DFU)')
R('R34', '100k', 'VBUS_SENSE', 'GND', (66.6, 43.6), group='PWR')
part('U6', 'USBLC6-2SC6', 'Power_Protection:USBLC6-2SC6', 'Package_TO_SOT_SMD:SOT-23-6',
     {'1':'USB_DN','6':'USB_DN','3':'USB_DP','4':'USB_DP','2':'GND','5':'VBUS'}, (55.2, 42.6),
     lcsc='C7519', mpn='USBLC6-2SC6', group='PWR', desc='Proteccion ESD USB')

# ================================================================ cargador LiPo con power-path
part('U4', 'BQ24075RGT', 'Battery_Management:BQ24075RGT', 'Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.6x1.6mm',
     {'1':'TS','2':'VBAT','3':'VBAT','4':'GND','5':'EN2','6':'GND','7':'PGOOD_SENSE','8':'GND','9':'CHG_N',
      '10':'VSYS','11':'VSYS','12':'ILIM','13':'VBUS','14':None,'15':'GND','16':'ISET','17':'GND'},
     (46.6, 46.6), lcsc='C15464', mpn='BQ24075RGTR', group='PWR', desc='Cargador LiPo ~450 mA con power-path')
R('R3', '10k', 'TS', 'GND', (42.6, 43.8), group='PWR', desc='sustituye al NTC')
R('R4', '10k', 'EN2', 'VBUS', (42.6, 45.6), group='PWR')
R('R5', '1.5k', 'ILIM', 'GND', (42.6, 47.4), group='PWR', desc='limite de entrada ~1.07 A (rango 1.1k-8k)')
R('R6', '2k', 'ISET', 'GND', (42.6, 49.2), group='PWR', desc='corriente de carga 890/2k = 445 mA')
C('C1', '1u', 'VBUS', 'GND', (46.6, 43.0), fp=C0603, group='PWR')
C('C2', '4.7u', 'VSYS', 'GND', (50.8, 45.4), fp=C0603, group='PWR')
C('C3', '4.7u', 'VBAT', 'GND', (50.8, 47.8), fp=C0603, group='PWR')
R('R8', '10k', 'CHG_N', 'CHG_SENSE', (46.6, 50.2), group='PWR')
R('R9', '10k', 'PGOOD_SENSE', '3V3', (49.0, 50.2), group='PWR')
part('D3', 'ROSA', 'Device:LED', 'LED_SMD:LED_0603_1608Metric', {'1': 'CHG_N', '2': 'LEDC_A'}, (68.6, 50.6),
     lcsc='C2977076', mpn='XL-1608UPC-06 (rosa)', group='PWR', desc='Encendido = cargando (ventana corazon trasera)')
R('R7', '1k', 'VSYS', 'LEDC_A', (68.6, 48.6), group='PWR')
part('J2', 'BATERIA', 'Connector_Generic_MountingPin:Conn_01x02_MountingPin',
     'Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal', {'1': 'VBAT', '2': 'GND', 'MP': None},
     (65.0, 5.6), lcsc='C54582899', mpn='XY-S2B-PH-SM4-TB (JST PH 2.0)', group='PWR', dir='+y', keypads='num',
     desc='LiPo 3.7 V 1000 mAh 603450 con proteccion')
R('R15', '100k', 'VBAT', 'VBAT_SENSE', (31.6, 46.0), group='PWR')
R('R16', '100k', 'VBAT_SENSE', 'GND', (31.6, 47.8), group='PWR')
C('C7', '100n', 'VBAT_SENSE', 'GND', (31.6, 49.6), group='PWR')

# ================================================================ 3.3 V buck-boost
part('U5', 'TPS63031DSK', 'Regulator_Switching:TPS63031DSK', 'Package_SON:WSON-10-1EP_2.5x2.5mm_P0.5mm_EP1.2x2mm',
     {'1':'3V3','2':'SW2','3':'GND','4':'SW1','5':'VSYS','6':'PWR_EN','7':'GND','8':'VSYS','9':'GND','10':'3V3','11':'GND'},
     (36.0, 45.4), lcsc='C15516', mpn='TPS63031DSKR', group='PWR', desc='3.3 V buck-boost')
C('C40', '100n', 'VSYS', 'GND', (33.3, 45.45), rot=90, group='PWR')   # VINA (pin 8) de U5, recomendado por TI
R('R41', '10k', 'USART1_RX', '3V3', (50.0, 36.0), group='MCU', desc='PA10 a nivel fijo: el bootloader no se engancha a USART1')
part('L1', '1.5u', 'Device:L', 'Inductor_SMD:L_1008_2520Metric', {'1': 'SW1', '2': 'SW2'}, (39.6, 45.45), rot=90,
     lcsc='C404803', mpn='TDK TFM252012ALMA1R5MTAA', group='PWR')
C('C4', '10u', 'VSYS', 'GND', (38.6, 48.5), fp=C0805, rot=180, group='PWR')   # entrada, junto al pin 5
C('C5', '22u', '3V3', 'GND', (38.6, 42.5), fp=C0805, rot=180, group='PWR')   # salida, junto al pin 1
C('C6', '22u', '3V3', 'GND', (38.6, 40.3), fp=C0805, rot=180, group='PWR')

# ================================================================ encendido (boton lateral con autoenclavamiento)
part('SW1', 'ON/OFF', 'Switch:SW_Push', 'Button_Switch_SMD:SW_SPST_EVQP7C', {'1': 'VSYS', '2': 'BTN'},
     (52.0, 2.0), lcsc='C388883', mpn='Panasonic EVQP7C01P', group='UI', dir='-y', keypads='num',
     desc='Encendido / apagar pantalla (tecla corazon). Corta: pantalla on/off (la musica sigue). Larga: apagar')
# PWR_EN = BTN OR VBUS OR PWR_HOLD  -> con el USB-C enchufado la placa SIEMPRE tiene 3.3 V (primera programacion)
part('D1', 'BAT54C', 'Diode:BAT54C', 'Package_TO_SOT_SMD:SOT-23', {'1': 'BTN', '2': 'VBUS', '3': 'PWR_EN'},
     (50.0, 7.0), lcsc='C916424', mpn='BAT54C', group='UI', desc='Encendido por boton o por USB')
part('D4', 'BAT54C', 'Diode:BAT54C', 'Package_TO_SOT_SMD:SOT-23', {'1': 'PWR_HOLD', '2': None, '3': 'PWR_EN'},
     (50.0, 11.0), lcsc='C916424', mpn='BAT54C', group='UI', desc='Autoenclavamiento por el MCU')
R('R10', '100k', 'BTN', 'GND', (46.6, 6.0), group='UI')
R('R11', '100k', 'PWR_EN', 'GND', (53.4, 6.0), group='UI')
R('R12', '100k', 'BTN', 'BTN_SENSE', (46.6, 8.0), group='UI')
R('R13', '1M', 'BTN_SENSE', 'GND', (53.4, 8.0), group='UI', desc='BTN_SENSE = 0.91*VSYS: alto valido tambien con bateria baja')
# botones de volumen en el canto superior (luna = -, estrella = +), pull-up interno del STM32, antirrebote por firmware
part('SW4', 'VOL+', 'Switch:SW_Push', 'Button_Switch_SMD:SW_SPST_EVQP7C', {'1': 'VOL_UP', '2': 'GND'},
     (41.2, 2.0), lcsc='C388883', mpn='Panasonic EVQP7C01P', group='UI', dir='-y', keypads='num', desc='Subir volumen (tecla estrella)')
part('SW5', 'VOL-', 'Switch:SW_Push', 'Button_Switch_SMD:SW_SPST_EVQP7C', {'1': 'VOL_DN', '2': 'GND'},
     (32.4, 2.0), lcsc='C388883', mpn='Panasonic EVQP7C01P', group='UI', dir='-y', keypads='num', desc='Bajar volumen (tecla luna)')


# ================================================================ pantalla 2.8" IPS ST7789V + tactil GT911 (HP28030-DCT)
# Pinout del fabricante (DUOWEISI, igual para TFT/IPS y para soldar/enchufar):
lcd = {'1':'GND','2':'LCD_RST','3':'LCD_SCK','4':'LCD_DC','5':'LCD_CS','6':'LCD_MOSI','7':'LCD_MISO',
       '8':'GND','9':'3V3','10':'LED_A','11':'LED_K','12':'LED_K','13':'LED_K','14':'LED_K',
       '15':None,'16':None,'17':None,'18':None,'MP':'GND'}
part('J3', 'LCD 18p', 'Connector_Generic_MountingPin:Conn_01x18_MountingPin',
     'Connector_FFC-FPC:Hirose_FH12-18S-0.5SH_1x18-1MP_P0.50mm_Horizontal', lcd, (79.2, 20.4),
     lcsc='C506792', mpn='Hirose FH12-18S-0.5SH(55)', group='LCD', dir='-x', keypads='num',
     desc='Pantalla HP28030-DCT, pinout del fabricante')
part('J4', 'CTP 6p', 'Connector_Generic_MountingPin:Conn_01x06_MountingPin',
     'Connector_FFC-FPC:Hirose_FH12-6S-0.5SH_1x06-1MP_P0.50mm_Horizontal',
     {'1':'GND','2':'TP_RST','3':'TP_INT','4':'I2C_SDA','5':'I2C_SCL','6':'3V3','MP':'GND'}, (79.2, 37.6),
     lcsc='C202118', mpn='Hirose FH12-6S-0.5SH(55)', group='LCD', dir='-x', keypads='num',
     desc='Tactil GT911 (cable de 6 pines), pinout del fabricante')
# Conectores ESPEJO (mismo FH12, orden de pines invertido), al otro lado de la ranura con la boca hacia +x.
# El plano no marca el pin 1 del flex y el FH12 solo contacta por debajo: segun como llegue el flex,
# se enchufa en J3/J4 o en J8/J9 (espejo). Solo uno de cada pareja se usa.
lcdB = {str(k): lcd[str(19 - k)] for k in range(1, 19)}; lcdB['MP'] = 'GND'
part('J8', 'LCD 18p espejo', 'Connector_Generic_MountingPin:Conn_01x18_MountingPin',
     'Connector_FFC-FPC:Hirose_FH12-18S-0.5SH_1x18-1MP_P0.50mm_Horizontal', lcdB, (67.6, 20.4),
     lcsc='C506792', mpn='Hirose FH12-18S-0.5SH(55)', group='LCD', dir='+x', keypads='num',
     desc='Igual que J3 con pines invertidos (por si el flex llega al reves)')
ctp = {'1':'GND','2':'TP_RST','3':'TP_INT','4':'I2C_SDA','5':'I2C_SCL','6':'3V3'}
part('J9', 'CTP 6p espejo', 'Connector_Generic_MountingPin:Conn_01x06_MountingPin',
     'Connector_FFC-FPC:Hirose_FH12-6S-0.5SH_1x06-1MP_P0.50mm_Horizontal',
     dict({str(k): ctp[str(7 - k)] for k in range(1, 7)}, MP='GND'), (67.6, 37.6),
     lcsc='C202118', mpn='Hirose FH12-6S-0.5SH(55)', group='LCD', dir='+x', keypads='num',
     desc='Igual que J4 con pines invertidos (por si el flex llega al reves)')
part('Q1', 'AO3400A', 'Transistor_FET:AO3400A', 'Package_TO_SOT_SMD:SOT-23', {'1': 'LCD_BL_PWM', '2': 'GND', '3': 'LED_K'},
     (77.0, 30.6), lcsc='C20917', mpn='AO3400A', group='LCD', desc='Brillo de pantalla (PWM)')
R('R28', '0', 'LED_A', '3V3', (80.6, 29.4), group='LCD', desc='puente; el brillo se regula con PWM en Q1 (medir corriente en la 1a placa)')
R('R30', '100k', 'LCD_BL_PWM', 'GND', (80.6, 31.6), group='LCD')
R('R31', '4.7k', 'I2C_SCL', '3V3', (76.4, 43.8), group='LCD')
R('R32', '4.7k', 'I2C_SDA', '3V3', (78.4, 43.8), group='LCD')
C('C35', '1u', '3V3', 'GND', (81.0, 43.8), fp=C0603, group='LCD')

# ================================================================ mecanicos
part('H1', 'M2', 'Mechanical:MountingHole', 'MountingHole:MountingHole_2.2mm_M2', {}, (80.0, 4.6), group='MEC')
part('H2', 'M2', 'Mechanical:MountingHole', 'MountingHole:MountingHole_2.2mm_M2', {}, (80.0, 49.4), group='MEC')

# solo PCB (modelos 3D): pantalla y bateria
# AliExpress DUOWEISI 'IPS HP28030-DCT': 66.95 x 47.80 x 3.56 mm (con CTP), AA 57.60 x 43.20,
# margenes AA 2.43 (lado opuesto al flex) / 6.92 (lado flex) -> AA desplazada 2.245 mm lejos del flex.
# Flex de 18 pines por el lado corto (derecha vista de frente). ST7789V (SPI 4 hilos) + GT911 (I2C).
DISPLAY = dict(w=66.95, h=47.8, t=3.56, cx=38.445, cy=27.0, aa_w=57.6, aa_h=43.2, aa_dx=-2.245)
BATTERY = dict(w=50.0, h=34.0, t=6.0, cx=47.0, cy=27.0, gap=3.4)
FPC_SLOT = dict(x0=72.6, x1=74.2, y0=12.0, y1=46.0)
