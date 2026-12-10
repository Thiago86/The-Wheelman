/* Janela + contexto OpenGL de desktop (Windows: Win32/WGL, Linux: X11/GLX). Usado so no executavel "driver_play". */
#pragma once
int   disp_create(int w, int h, const char *title);   /* thread principal */
int   disp_pump(void);                                /* thread principal; 0 = janela fechada */
void  disp_make_current(void);                        /* thread que vai chamar GL */
void  disp_swap(void);
void *disp_getproc(const char *name);
void  disp_size(int *w, int *h);
int   disp_poll_mouse(int *ev, int *x, int *y);   /* fila de mouse: ev 1=down 2=move(arrastando) 3=up; 0 = vazia */
int   disp_key(int k);   /* teclado: 0=esq(A/seta) 1=dir(D/seta) 2=cima(W) 3=baixo(S) -> 1 se pressionada */
