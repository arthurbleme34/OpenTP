
/* Telecommande : lit des ordres dans le tube $PILOT_IN, repond dans $PILOT_OUT ; l'emulation est figee entre deux ordres */
#include "dosbox.h"
#include "mem.h"
#include "mouse.h"
#include "keyboard.h"
#include "SDL.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
extern HostPt MemBase;
Bitu MEM_TotalPages(void);
SDL_Surface *PILOT_Surface(void);
static FILE *in, *out; static long left_ms=0, total=0; static bool init=false;
static std::string stopwatch; 
/* attente conditionnelle : adresse 32 bits >= valeur */
static Bit32u w_addr=0,w_val=0; static bool w_on=false;
struct Rec{Bit32u a,n;}; static std::vector<Rec> rec; static Bit32u rec_key=0,rec_last=0; static FILE*recf=0;
static Bit32u rd(Bit32u a){return host_readd(MemBase+a);}
#include "regs.h"
#include "paging.h"
bool PILOT_on=false; static FILE*tr=0; static long tr_n=0,tr_every=1,tr_k=0; static bool tr_done=false,in_tick=false;
static const Bit32u CB=0x178000,DB=0x15d000;
static void state(char tag){
  fputc(tag,tr); Bit32u T=DB+0xb1515; static const Bit32u P[3]={0xd3b00,0xd3b08,0xd3b10};
  for(int i=0;rd(T+i*8);i++){Bit32u a=i<3?rd(DB+P[i]):rd(T+i*8); fwrite(MemBase+a,1,rd(T+i*8+4),tr);}
  fwrite(MemBase+DB+0xb14b0,1,64,tr);
}
static char inj[1024]="";
/* valeurs a ecrire au tic k de la trace, juste apres l'enregistrement de l'etat (donc visibles de ce tic et des ordres joues apres lui) */
struct Poke{long k;Bit32u n,a,v;}; static std::vector<Poke> pokes;
static void poke_at(long k){ for(size_t j=0;j<pokes.size();j++) if(pokes[j].k==k){Poke&p=pokes[j]; Bit32u a=p.a;
  if(p.a>=0x80000000u){a=rd(DB+(p.a&0xfffff))+((p.a>>20)&0x7ff);}       /* pointeur : 0x80000000 | decalage << 20 | adresse du pointeur */
  else a+=DB;
  if(p.n==1)MemBase[a]=(Bit8u)p.v; else if(p.n==2)host_writew(MemBase+a,(Bit16u)p.v); else host_writed(MemBase+a,p.v);
  fputc('P',tr); fputc((int)p.n,tr); fwrite(&p.a,4,1,tr); fwrite(&p.v,4,1,tr);} }
static void inject(void){ FILE*f=fopen(inj,"rb"); inj[0]=0; if(!f)return; Bit32u T=DB+0xb1515; static const Bit32u P[3]={0xd3b00,0xd3b08,0xd3b10};
  for(int i=0;rd(T+i*8);i++){Bit32u a=i<3?rd(DB+P[i]):rd(T+i*8); fread(MemBase+a,1,rd(T+i*8+4),f);} fclose(f);
  Bit8u m=MemBase[DB+0xd66f1]; MemBase[DB+0xd7761]=m==0; MemBase[DB+0xd7759]=m==1; MemBase[DB+0xd775e]=m==2;
  host_writew(MemBase+DB+0xd6656,0); MemBase[DB+0xba0f8]=0xff; host_writew(MemBase+DB+0xd666e,1);
}
void PILOT_Bp(Bit32u e){
  if(e==CB+0x12b1f&&inj[0]) inject();
  if(e==CB+0x12b1f){ if(tr_n<=0){PILOT_on=false;tr_done=true;fclose(tr);tr=0;return;} tr_n--; if(tr_k++%tr_every==0)state('S'); poke_at(tr_k-1); in_tick=true; }
  else if(!tr_k) return;                 /* reprise au milieu d'un tic : on attend le suivant */
  else if(e==CB+0x11d43){in_tick=false; fputc('E',tr);}
  else if(e==CB+0x2170c){ if(reg_eax<rd(reg_ebp+0x18)){Bit32u o=(reg_eax-rd(DB+0xd3b10))/200; if(MemBase[reg_eax+4]){Bit16u i=(Bit16u)o; Bit32u s=rd(DB+0xd3af4); fputc('O',tr); fwrite(&i,2,1,tr); fwrite(&s,4,1,tr);}}}
  else if(e==CB+0x18b92&&in_tick){Bit32u c=rd(reg_esp)-CB; fputc('R',tr); fwrite(&c,4,1,tr);}
}
static void rep(const char*s){fprintf(out,"%s\n",s);fflush(out);}
void PILOT_Tick(void){
  if(!init){init=true; const char*i=getenv("PILOT_IN"),*o=getenv("PILOT_OUT"); if(!i||!o)exit(9); out=fopen(o,"a"); in=fopen(i,"r"); if(!in||!out)exit(8);}
  total++;
  if(tr_done){tr_done=false;left_ms=0;rep("fini");}
  if(recf){Bit32u k=rd(rec_key); if(k!=rec_last){rec_last=k; for(size_t j=0;j<rec.size();j++) fwrite(MemBase+rec[j].a,1,rec[j].n,recf);}}
  if(w_on){ if(rd(w_addr)>=w_val){w_on=false;left_ms=0;rep("ok atteint");} else if(--left_ms<=0){w_on=false;rep("delai");} else return; }
  else if(left_ms>0){ if(--left_ms>0) return; rep("ok"); }
  char l[4096];
  for(;;){
    if(!fgets(l,sizeof l,in)){ if(recf)fclose(recf); exit(0);}
    char c[32]="",s[2048]=""; double a=0,b=0; int n=0;
    if(sscanf(l,"%31s%n",c,&n)<1) continue; const char*r=l+n;
    if(!strcmp(c,"run")){left_ms=atol(r); if(left_ms>0) return; rep("ok");}
    else if(!strcmp(c,"until")){long ms=0; unsigned x,v; if(sscanf(r,"%x %u %ld",&x,&v,&ms)==3){w_addr=x;w_val=v;left_ms=ms;w_on=true;return;} rep("err");}
    else if(!strcmp(c,"move")){sscanf(r,"%lf %lf",&a,&b); Mouse_CursorMoved((float)a,(float)b,0,0,true); rep("ok");}
    else if(!strcmp(c,"abs")){sscanf(r,"%lf %lf",&a,&b); Mouse_CursorMoved(0,0,(float)a,(float)b,false); rep("ok");}
    else if(!strcmp(c,"down")){Mouse_ButtonPressed((Bit8u)atoi(r));rep("ok");}
    else if(!strcmp(c,"up")){Mouse_ButtonReleased((Bit8u)atoi(r));rep("ok");}
    else if(!strcmp(c,"kd")){KEYBOARD_AddKey((KBD_KEYS)atoi(r),true);rep("ok");}
    else if(!strcmp(c,"ku")){KEYBOARD_AddKey((KBD_KEYS)atoi(r),false);rep("ok");}
    else if(!strcmp(c,"shot")){sscanf(r,"%2047s",s); SDL_Surface*f=PILOT_Surface(); rep(f&&!SDL_SaveBMP(f,s)?"ok":"err");}
    else if(!strcmp(c,"dump")){unsigned x=0,k=0; sscanf(r,"%x %u %2047s",&x,&k,s); FILE*f=fopen(s,"wb"); if(f){fwrite(MemBase+x,1,k,f);fclose(f);rep("ok");}else rep("err");}
    else if(!strcmp(c,"load")){unsigned x=0; sscanf(r,"%x %2047s",&x,s); FILE*f=fopen(s,"rb"); if(f){size_t k=fread(MemBase+x,1,16<<20,f);fclose(f);sprintf(s,"ok %u",(unsigned)k);rep(s);}else rep("err");}
    else if(!strcmp(c,"r")){unsigned x=0,k=1; sscanf(r,"%x %u",&x,&k); std::string o; char q[16]; while(k--){sprintf(q,"%08x ",rd(x));o+=q;x+=4;} rep(o.c_str());}
    else if(!strcmp(c,"w8")||!strcmp(c,"w16")||!strcmp(c,"w32")){unsigned x=0;int v=0;sscanf(r,"%x %d",&x,&v); if(c[1]=='8')MemBase[x]=(Bit8u)v; else if(c[1]=='1')host_writew(MemBase+x,(Bit16u)v); else host_writed(MemBase+x,(Bit32u)v); rep("ok");}
    else if(!strcmp(c,"rec")){ /* rec <cle> <fichier> a n a n ... : copie ces blocs a chaque changement du mot cle */
      unsigned k; int m=0; if(recf){fclose(recf);recf=0;} rec.clear();
      if(sscanf(r,"%x %2047s%n",&k,s,&m)==2){r+=m; unsigned x,q; int z; while(sscanf(r,"%x %u%n",&x,&q,&z)==2){Rec e={x,q};rec.push_back(e);r+=z;} rec_key=k;rec_last=rd(k);recf=fopen(s,"wb");} rep("ok");}
    else if(!strcmp(c,"find")){ unsigned char p[256];int k=0;unsigned x;int z; while(k<256&&sscanf(r,"%2x%n",&x,&z)==1){p[k++]=x;r+=z;} std::string o;char q[16];int hits=0; size_t N=MEM_TotalPages()*4096; for(size_t i=0;i+k<N&&hits<20;i++) if(!memcmp(MemBase+i,p,k)){sprintf(q,"%x ",(unsigned)i);o+=q;hits++;} rep(o.c_str());}
    else if(!strcmp(c,"poke")){Poke p; if(sscanf(r,"%ld %u %x %u",&p.k,&p.n,&p.a,&p.v)==4){pokes.push_back(p);rep("ok");}else rep("err");}
    else if(!strcmp(c,"nopoke")){pokes.clear();rep("ok");}
    else if(!strcmp(c,"inject")){sscanf(r,"%1023s",inj);rep("ok");}
    else if(!strcmp(c,"trace")){tr_every=1;tr_k=0;if(sscanf(r,"%2047s %ld %ld",s,&tr_n,&tr_every)>=2&&(tr=fopen(s,"wb"))){PILOT_on=true;left_ms=2000000000;return;}rep("err");}
    else if(!strcmp(c,"t")){sprintf(s,"%ld",total);rep(s);}
    else if(!strcmp(c,"quit")){rep("bye"); if(recf)fclose(recf); exit(0);}
    else rep("inconnu");
  }
}
