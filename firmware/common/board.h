/* Euterpe - soporte comun de la placa (STM32F412RE): registros, reloj, tiempo, pines.
 * Pines (scripts/parts.py): ver firmware/test_pantalla/main.c para la lista completa. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define REG(a) (*(volatile uint32_t *)(a))
#define GPIOA 0x40020000u
#define GPIOB 0x40020400u
#define GPIOC 0x40020800u
#define GPIOD 0x40020C00u
#define RCC_AHB1ENR REG(0x40023830)
#define RCC_APB1ENR REG(0x40023840)
#define RCC_APB2ENR REG(0x40023844)

enum { PIN_IN = 0, PIN_OUT = 1, PIN_AF = 2, PIN_ANALOG = 3 };
enum { PULL_NONE = 0, PULL_UP = 1, PULL_DOWN = 2 };

extern volatile uint32_t board_ms;
extern uint32_t board_sysclk;           /* 96 MHz con HSE, 16 MHz si el cristal no arranca */
extern bool board_hse_ok;

void board_init(void);                  /* reloj, SysTick 1 ms, contador de ciclos, PWR_HOLD alto */
void delay_ms(uint32_t ms);
/* watchdog (IWDG, ~8 s): si el programa se cuelga, la placa se reinicia sola */
void watchdog_start(void);
void watchdog_kick(void);
/* motivo del ultimo reinicio, leido una vez al arrancar: */
typedef struct { uint32_t watchdog, fault, fault_pc, fault_lr; } reset_info_t;
extern reset_info_t board_reset;
void delay_us(uint32_t us);
void pin_mode(uint32_t port, int pin, int mode);
void pin_pull(uint32_t port, int pin, int pull);
void pin_af(uint32_t port, int pin, int af);
void pin_speed_high(uint32_t port, int pin);
void pin_od(uint32_t port, int pin);
static inline void pin_set(uint32_t port, int pin, int v) { REG(port + 0x18) = v ? (1u << pin) : (1u << (pin + 16)); }
static inline int pin_get(uint32_t port, int pin) { return (REG(port + 0x10) >> pin) & 1; }

/* ESP32: UART0 por USART2 (PA2/PA3), EN = PC0, IO0 = PC1. Deja el ESP32 arrancado normal y el puente USB activo. */
void esp32_uart_init(void);

/* usb_dfu_rt.c */
void usb_init(void);
void usb_bridge_start(void);
extern volatile uint32_t usb_bridge_host_bytes;        /* cambia cada vez que el PC usa el puente (bytes, velocidad, DTR/RTS) */
extern void (*volatile usb_bridge_rx_tap)(uint8_t c);  /* cada byte que llega del ESP32 (se llama desde la interrupcion) */
int usb_bridge_inject(const uint8_t *p, uint32_t n);   /* mandar bytes al ESP32 desde el propio STM32; 0 si no caben */
uint32_t usb_bridge_baud(void);
void usb_bridge_set_baud(uint32_t baud);
void enter_bootloader(void);
