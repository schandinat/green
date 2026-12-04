/* Minimal fake SDL 1.2 for running green headless under qemu-arm.
 * FAKESDL_SCRIPT: lines of  key <sym> | wait <ms> | mark <name> | quit
 * FAKESDL_OUT: directory for <name>.ppm   */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static SDL_Surface *screen;
static FILE *script;
static SDL_Event q[256]; static int qh, qt;
static SDL_NewTimerCallback tcb; static void *tparam; static Uint32 tint, tnext;
static Uint32 wait_until; static int waiting;

Uint32 SDL_GetTicks(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec*1000u + ts.tv_nsec/1000000u; }
static void qpush(SDL_Event *e){ q[qt++ & 255] = *e; }
int SDL_PushEvent(SDL_Event *e){ qpush(e); return 0; }
int SDL_Init(Uint32 f){ return 0; }
void SDL_Quit(void){}
char *SDL_GetError(void){ return (char*)"fake"; }
void SDL_WM_SetCaption(const char *a, const char *b){}
int SDL_ShowCursor(int t){ return 0; }
Uint8 SDL_GetMouseState(int *x, int *y){ if(x)*x=0; if(y)*y=0; return 0; }
static SDL_PixelFormat *mkfmt(void){ SDL_PixelFormat *f = calloc(1,sizeof *f); f->BitsPerPixel=32; f->BytesPerPixel=4;
  f->Rmask=0xff0000; f->Gmask=0xff00; f->Bmask=0xff; f->Rshift=16; f->Gshift=8; f->Bshift=0; return f; }
static SDL_Surface *mk(int w,int h){ SDL_Surface *s = calloc(1,sizeof *s); s->format=mkfmt(); s->w=w; s->h=h; s->pitch=w*4; s->pixels=calloc(h,w*4); s->clip_rect.w=w; s->clip_rect.h=h; return s; }
SDL_Surface *SDL_SetVideoMode(int w,int h,int bpp,Uint32 flags){ screen = mk(w,h); return screen; }
SDL_Surface *SDL_GetVideoSurface(void){ return screen; }
SDL_Surface *SDL_CreateRGBSurface(Uint32 fl,int w,int h,int bpp,Uint32 r,Uint32 g,Uint32 b,Uint32 a){ return mk(w,h); }
void SDL_FreeSurface(SDL_Surface *s){}
int SDL_LockSurface(SDL_Surface *s){ return 0; }
void SDL_UnlockSurface(SDL_Surface *s){}
int SDL_Flip(SDL_Surface *s){ return 0; }
void SDL_UpdateRect(SDL_Surface *s,Sint32 x,Sint32 y,Uint32 w,Uint32 h){}
Uint32 SDL_MapRGB(const SDL_PixelFormat *f,Uint8 r,Uint8 g,Uint8 b){ return (r<<16)|(g<<8)|b; }
int SDL_FillRect(SDL_Surface *s,SDL_Rect *r,Uint32 c){ int x0=0,y0=0,x1=s->w,y1=s->h,x,y;
  if(r){x0=r->x;y0=r->y;x1=x0+r->w;y1=y0+r->h;} if(x0<0)x0=0; if(y0<0)y0=0; if(x1>s->w)x1=s->w; if(y1>s->h)y1=s->h;
  for(y=y0;y<y1;y++) for(x=x0;x<x1;x++) ((Uint32*)((char*)s->pixels+y*s->pitch))[x]=c; return 0; }
SDL_TimerID SDL_AddTimer(Uint32 i, SDL_NewTimerCallback cb, void *p){ tcb=cb; tparam=p; tint=i; tnext=SDL_GetTicks()+i; return (SDL_TimerID)1; }
SDL_bool SDL_RemoveTimer(SDL_TimerID t){ tcb=NULL; return SDL_TRUE; }
static void tick(void){ Uint32 n=SDL_GetTicks(); if(tcb && n>=tnext){ Uint32 r=tcb(tint,tparam); tnext=n+(r?r:tint); } }

static void mark(const char *name){ char p[600]; const char *d=getenv("FAKESDL_OUT"); snprintf(p,sizeof p,"%s/%s.ppm",d?d:".",name);
  FILE *f=fopen(p,"wb"); if(!f) return; fprintf(f,"P6\n%d %d\n255\n",screen->w,screen->h);
  for(int y=0;y<screen->h;y++) for(int x=0;x<screen->w;x++){ Uint32 c=((Uint32*)((char*)screen->pixels+y*screen->pitch))[x]; fputc(c>>16,f); fputc(c>>8,f); fputc(c,f);} fclose(f); }

/* pull the next script command that yields an event; return 0 if nothing yet */
static int script_step(void){
  char line[256]; SDL_Event e; unsigned v;
  if(waiting){ if(SDL_GetTicks()<wait_until) return 0; waiting=0; }
  if(!script){ const char *s=getenv("FAKESDL_SCRIPT"); script=s?fopen(s,"r"):NULL; if(!script){ memset(&e,0,sizeof e); e.type=SDL_QUIT; qpush(&e); return 1; } }
  while(fgets(line,sizeof line,script)){
    char name[200];
    if(sscanf(line,"key %u",&v)==1){ memset(&e,0,sizeof e); e.type=SDL_KEYDOWN; e.key.state=SDL_PRESSED; e.key.keysym.sym=v; qpush(&e);
       e.type=SDL_KEYUP; e.key.state=SDL_RELEASED; qpush(&e); return 1; }
    if(sscanf(line,"wait %u",&v)==1){ waiting=1; wait_until=SDL_GetTicks()+v; return 0; }
    if(sscanf(line,"mark %199s",name)==1){ mark(name); continue; }
    if(!strncmp(line,"quit",4)) break;
  }
  memset(&e,0,sizeof e); e.type=SDL_QUIT; qpush(&e); return 1;
}
int SDL_PollEvent(SDL_Event *e){ tick(); if(qh!=qt){ *e=q[qh++&255]; return 1; } return 0; }
int SDL_WaitEvent(SDL_Event *e){ for(;;){ tick(); if(qh!=qt){ *e=q[qh++&255]; return 1; } if(script_step()) continue; usleep(3000); } }
