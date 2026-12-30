/* scenario : lignes "image type x y" ; m=souris d=bas u=haut k=touche p=photo t=texte q */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
static int fr=0; static Uint32 T=0; static FILE*f; static int nf=-1; static char ty; static char a[64]; static int b;
static void nx(void){ if(!f)f=fopen(getenv("SCN"),"r"); if(!f||fscanf(f,"%d %c %63s %d",&nf,&ty,a,&b)!=4) nf=1<<30; }
int __wrap_SDL_PollEvent(SDL_Event*e){ if(nf<0)nx(); if(nf>fr||ty=='p'||nf==1<<30) return 0; SDL_zerop(e); int x=atoi(a);
 if(ty=='m'){e->type=SDL_MOUSEMOTION;e->motion.x=x;e->motion.y=b;}
 if(ty=='d'||ty=='u'||ty=='D'||ty=='U'){int dn=ty=='d'||ty=='D';e->type=dn?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;e->button.x=x;e->button.y=b;e->button.button=(ty=='D'||ty=='U')?SDL_BUTTON_RIGHT:SDL_BUTTON_LEFT;}
 if(ty=='k'||ty=='K'){e->type=ty=='k'?SDL_KEYDOWN:SDL_KEYUP;e->key.keysym.sym=x;}
 if(ty=='t'){e->type=SDL_TEXTINPUT;SDL_strlcpy(e->text.text,a,32);}
 if(ty=='q')e->type=SDL_QUIT;
 nx(); return 1; }
Uint32 __wrap_SDL_GetTicks(void){return T;} void __wrap_SDL_Delay(Uint32 n){T+=n;}
void __real_SDL_RenderPresent(SDL_Renderer*r);
void __wrap_SDL_RenderPresent(SDL_Renderer*r){ fr++; if(nf<=fr&&ty=='p'){int w,h;SDL_GetRendererOutputSize(r,&w,&h);SDL_Surface*s=SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_ARGB8888);SDL_RenderReadPixels(r,NULL,SDL_PIXELFORMAT_ARGB8888,s->pixels,s->pitch);char n[99];snprintf(n,99,"/tmp/app_%s.bmp",a);SDL_SaveBMP(s,n);SDL_FreeSurface(s);nx();} __real_SDL_RenderPresent(r);}
