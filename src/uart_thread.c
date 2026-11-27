#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

/* Macros and definitions */
#define UART_STACK_SIZE 1024
#define UART_PRIORITY   5

#define UART_NODE DT_CHOSEN(zephyr_console)

/* Function prototypes */
static void uart_thread(void *p1, void *p2, void *p3);

extern struct k_sem led_sem;

/* Thread definitions */
K_THREAD_DEFINE(uart_tid,
                UART_STACK_SIZE,
                uart_thread,
                NULL, NULL, NULL,
                UART_PRIORITY,
                0,
                0);

/* Function implementations */
static void uart_thread(void *p1, void *p2, void *p3)
{
    const struct device *uart = DEVICE_DT_GET(UART_NODE);

    if (!device_is_ready(uart)) {
        return;
    }

    //const char msg[] = "Hello World\r\n";

    while (1) {
        //for (int i = 0; msg[i] != '\0'; i++) {
        //    uart_poll_out(uart, msg[i]);
        //}

        k_sem_give(&led_sem);
        
        k_msleep(1000);
    }
}