#ifndef YSYX_SILICON_BRINGUP_APP_H
#define YSYX_SILICON_BRINGUP_APP_H

#include <stdbool.h>
#include <stdint.h>


// app_menu.c
void app_menu(void);
bool app_centered_text(uint32_t y, const char *str, uint16_t fg, uint16_t bg);

// snake.c
void snake(void);

// tetris.c
void tetris(void);

// shooter.c
void space_shooter(void);

// minesweeper.c
void minesweeper(void);

// mario.c
void mario(void);

// lissajous.c
void lissajous(void);

// sierpinski.c
void sierpinski(void);

// ant.c
void ant(void);

// conway.c
void conway(void);


// music.c
void music(void);

// sensor.c
void sensor(void);



// CoreMark
void coremark_run(void);

// wifi_manager.c
void wifi_manager(void);

// net_test.c
void net_test(void);

// world_info.c
void world_info(void);

// email.c
void email_app(void);

// Legacy UART1 diagnostic
void wifi_receive(void);



#endif