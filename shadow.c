// Bayangan proyeksi untuk Trainz 1.3.7 (dipasang ke libarm32_bridge.so, arm64). Versi uji 1.
#define _GNU_SOURCE
#include <link.h>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <time.h>
#include <stdarg.h>
#include <jni.h>
#include <dlfcn.h>
int __android_log_print(int,const char*,const char*,...);
#define LOG(...) __android_log_print(4,"SHADOWHOOK",__VA_ARGS__)
typedef unsigned U;

static void (*o_src)(U,int,const char*const*,const int*);
static void (*o_link)(U),(*o_use)(U),(*o_en)(U),(*o_dis)(U),(*o_blend)(U,U),(*o_dmask)(unsigned char);
static void (*o_sfunc)(U,int,U),(*o_sop)(U,U,U),(*o_smask)(U),(*o_fbo)(U,U),(*o_clear)(U),(*o_draw)(U,int,U,const void*);
static int  (*o_uni)(U,const char*);
static void (*uni1f)(int,float),(*polyofs)(float,float),(*clearS)(int);

// status GL yang dilacak supaya bisa dikembalikan
static U prog, fbo, bSrc=1, bDst=0, sFunc=0x207, sVal=0xffffffffu, sFail=0x1E00, sZf=0x1E00, sZp=0x1E00, sMask=0xffffffffu;
static int sRef, blendOn, depthOn, stencilOn, offsetOn, dWrite=1;
static int zloc[4096], lloc[4096]; static float zoom=1.0f;
static float lk[4]={1,1,1,0};   // terang, kontras, warna, hangat
extern void glUniform4f(int,float,float,float,float);
static int loc[4096];            // lokasi uShadow+1 per program
static long nShadow, nFrame, sNoProg, sBlend, sDepth, sSmall, sBudget;
// batas bayangan per frame: naik kalau lancar, turun kalau berat
static int maxB=400, budget=150, used;
static double lastT, avg=33.0;
static char cfg[512];
static float dark=0.42f;
static FILE*(*o_fopen)(const char*,const char*);
static int (*o_open)(const char*,int,...);
static void seen(const char*p){ if(p && strstr(p,"trainzoptions.txt") && strlen(p)<sizeof(cfg)) strcpy(cfg,p); }
static FILE*h_fopen(const char*p,const char*m){ seen(p); return o_fopen(p,m); }
static int h_open(const char*p,int fl,...){
  va_list a; va_start(a,fl); int mode=va_arg(a,int); va_end(a);
  seen(p); return o_open(p,fl,mode);
}
static void settings(void){
  if(!cfg[0]) return;
  FILE*f=fopen(cfg,"r"); if(!f) return;
  char line[256]; int v, m=400, g=42;
  while(fgets(line,sizeof(line),f)){
    if(sscanf(line,"-bayangan=%d",&v)==1 && v>=0 && v<=2000) m=v;
    if(sscanf(line,"-gelap=%d",&v)==1 && v>=5 && v<=90) g=v;
  }
  fclose(f);
  if(m!=maxB || (int)(dark*100+0.5f)!=g) LOG("setelan: bayangan=%d gelap=%d",m,g);
  maxB=m; dark=g/100.0f;
}
static void frame(void){
  struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
  double now=t.tv_sec*1000.0+t.tv_nsec/1e6, dt=now-lastT;
  if(dt<5.0) return;                 // clear kedua di frame yang sama
  lastT=now; used=0;
  static int tick; if(tick++%90==0) settings();
  const char*e;   // nilai dari panel di layar, mengalahkan file
  if((e=getenv("TZ_ZOOM"))) zoom=atoi(e)/100.0f;
  if((e=getenv("TZ_BAYANGAN"))) maxB=atoi(e);
  if((e=getenv("TZ_GELAP"))) dark=atoi(e)/100.0f;
  if((e=getenv("TZ_TERANG"))) lk[0]=atoi(e)/100.0f;
  if((e=getenv("TZ_KONTRAS"))) lk[1]=atoi(e)/100.0f;
  if((e=getenv("TZ_WARNA"))) lk[2]=atoi(e)/100.0f;
  if((e=getenv("TZ_HANGAT"))) lk[3]=(atoi(e)-20)/200.0f;
  if(dt<200.0) avg=avg*0.9+dt*0.1;   // abaikan jeda loading
  if(avg>40.0) budget-=8; else if(avg<35.0) budget+=4;
  if(budget<0) budget=0;
  if(budget>maxB) budget=maxB;
  if(++nFrame%300==0){ LOG("frame %ld, %.0f ms, batas %d, gambar bayangan %ld",nFrame,avg,budget,nShadow);
    LOG("dilewati: shader %ld, blend %ld, depth %ld, kecil %ld, batas %ld",sNoProg,sBlend,sDepth,sSmall,sBudget);
    nShadow=sNoProg=sBlend=sDepth=sSmall=sBudget=0; }
}

static char* join(int n,const char*const*s,const int*len){
  size_t t=0; for(int i=0;i<n;i++) t+=(len&&len[i]>=0)?(size_t)len[i]:strlen(s[i]);
  char*o=malloc(t+1),*p=o; if(!o) return 0;
  for(int i=0;i<n;i++){ size_t l=(len&&len[i]>=0)?(size_t)len[i]:strlen(s[i]); memcpy(p,s[i],l); p+=l; }
  *p=0; return o;
}
// sisipkan 'add' menggantikan cut byte pada posisi at
static char* splice(const char*s,const char*at,size_t cut,const char*add){
  char*o=malloc(strlen(s)+strlen(add)+1); if(!o) return 0;
  size_t a=at-s; memcpy(o,s,a); strcpy(o+a,add); strcat(o,at+cut); return o;
}
static char* patch(const char*src){
  const char*m=strstr(src,"void main"); if(!m) return 0;
  const char*k1="vec4 screenPosition = mvp * vec4(position, 1.0);";
  const char*k2="vec4 screenPosition = mvp * vPos;";
  const char*v1=strstr(src,k1), *v2=strstr(src,k2);
  int obj = strstr(src,"// default.vsh")||strstr(src,"// notex.vsh")||
            (strstr(src,"Bump")&&strstr(src,"Main.vsh"));
  if((v1&&obj)||v2){                       // vertex shader objek
    const char*at=v2?v2:v1; const char*key=v2?k2:k1;
    const char*light = (!v2&&strstr(src,"lightDirection")) ? "lightDirection[0].xyz" : "mainLightDir";
    if(!strstr(src,"lightDirection")&&!strstr(src,"mainLightDir")) return 0;
    char add[1024];
    snprintf(add,sizeof(add),
      "vec3 sp = %s;\n"
      "if (uShadow + uShadowVS > 0.01) {\n"
      "  vec3 L = %s;\n"
      "  if (dot(L,L) < 0.01) L = vec3(0.35, 0.25, -0.9);\n"
      "  L = normalize(L); if (L.z > 0.0) L = -L; L.z = min(L.z, -0.35);\n"
      "  float t = max(sp.z - 0.05, 0.0) / (-L.z);\n"
      "  sp = vec3(sp.xy + L.xy * t, 0.05);\n"
      "}\n"
      "vec4 screenPosition = mvp * vec4(sp, 1.0);", v2?"vPos.xyz":"position", light);
    char*a=splice(src,at,strlen(key),add); if(!a) return 0;
    char*u=strstr(a,"\nuniform "); char*b=splice(a,u?u+1:strstr(a,"void main"),0,"uniform lowp float uShadow;\nuniform lowp float uShadowVS;\n"); free(a); return b;
  }
  if(!strstr(src,"gl_FragColor")) return 0;  // fragment shader
  const char*end=strrchr(src,'}'); if(!end) return 0;
  // hanya shader yang memakai discard (daun, pagar) yang perlu melihat alpha
  char*a=splice(src,end,0, strstr(src,"discard")
    ? "if (uShadow > 0.01) gl_FragColor = vec4(0.0, 0.0, 0.0, uShadow * step(0.3, gl_FragColor.a));\n"
    : "if (uShadow > 0.01) gl_FragColor = vec4(0.0, 0.0, 0.0, uShadow);\n");
  if(!a) return 0;
  char*b=splice(a,strstr(a,"void main"),0,"uniform lowp float uShadow;\n"); free(a); return b;
}
static char* addzoom(const char*src){
  if(!strstr(src,"gl_Position")||!strstr(src,"mvp")) return 0;
  const char*end=strrchr(src,'}'); if(!end) return 0;
  char*a=splice(src,end,0,"if (uZoom > 0.1) gl_Position.xy *= uZoom;\n"); if(!a) return 0;
  char*u=strstr(a,"\nuniform "); char*b=splice(a,u?u+1:strstr(a,"void main"),0,"uniform highp float uZoom;\n"); free(a); return b;
}
static char* addlook(const char*src){
  if(!strstr(src,"gl_FragColor")||strstr(src,"DiUI")) return 0;
  const char*end=strrchr(src,'}'); if(!end) return 0;
  char*a=splice(src,end,0,"if (uLook.x > 0.01) { lowp vec3 c = gl_FragColor.rgb * uLook.x; c = (c - 0.5) * uLook.y + 0.5; c = mix(vec3(dot(c, vec3(0.3, 0.6, 0.1))), c, uLook.z); gl_FragColor.rgb = c * vec3(1.0 + uLook.w, 1.0, 1.0 - uLook.w); }\n"); if(!a) return 0;
  char*u=strstr(a,"\nuniform "); char*b=splice(a,u?u+1:strstr(a,"void main"),0,"uniform mediump vec4 uLook;\n"); free(a); return b;
}
static void h_src(U s,int n,const char*const*str,const int*len){
  char*src=join(n,str,len), *p=src?patch(src):0;
  char*z=src?addzoom(p?p:src):0; if(z){ free(p); p=z; }
  char*w=src?addlook(p?p:src):0; if(w){ free(p); p=w; }
  if(p){ const char*c=p; if(strstr(p,"uShadowVS")) LOG("vertex shader %u dipasangi bayangan",s); o_src(s,1,&c,0); }
  else o_src(s,n,str,len);
  free(p); free(src);
}
static void h_link(U p){ o_link(p); if(p<4096){ int l=o_uni(p,"uShadow"); if(o_uni(p,"uShadowVS")<0) l=-1; loc[p]=l+1; zloc[p]=o_uni(p,"uZoom")+1; lloc[p]=o_uni(p,"uLook")+1; LOG("program %u bayangan=%s",p,l>=0?"ya":"tidak"); } }
static void h_use(U p){ prog=p; o_use(p); }
static void set(U c,int on){ if(c==0x0BE2) blendOn=on; else if(c==0x0B71) depthOn=on; else if(c==0x0B90) stencilOn=on; else if(c==0x8037) offsetOn=on; }
static void h_en(U c){ set(c,1); o_en(c); }
static void h_dis(U c){ set(c,0); o_dis(c); }
static void h_blend(U a,U b){ bSrc=a; bDst=b; o_blend(a,b); }
static void h_dmask(unsigned char w){ dWrite=w; o_dmask(w); }
static void h_sfunc(U f,int r,U m){ sFunc=f; sRef=r; sVal=m; o_sfunc(f,r,m); }
static void h_sop(U a,U b,U c){ sFail=a; sZf=b; sZp=c; o_sop(a,b,c); }
static void h_smask(U m){ sMask=m; o_smask(m); }
static void h_fbo(U t,U f){ fbo=f; o_fbo(t,f); }
static void h_clear(U m){
  if(fbo==0 && (m&0x100)){ // awal frame: bersihkan stencil juga
    frame();
    o_smask(0xff); clearS(0); o_clear(m|0x400); o_smask(sMask);
    return;
  }
  o_clear(m);
}
static void h_draw(U mode,int count,U type,const void*ix){
  // tampilan 2D digambar tanpa depth test, jadi tidak ikut di-zoom
  if(prog<4096&&zloc[prog]) uni1f(zloc[prog]-1, depthOn?zoom:1.0f);
  if(prog<4096&&lloc[prog]) glUniform4f(lloc[prog]-1, depthOn?lk[0]:0.0f, lk[1], lk[2], lk[3]);
  o_draw(mode,count,type,ix);
  int l = prog<4096 ? loc[prog]-1 : -1;
  if(fbo!=0) return;
  if(l<0){ sNoProg++; return; }           // shader belum ditangani
  // material kereta addon bisa memakai blend biasa sambil tetap menulis depth
  if(blendOn && !(bSrc==0x0302 && bDst==0x0303) && !(bSrc==1 && bDst==0)){ sBlend++; return; }
  if(!depthOn || !dWrite){ sDepth++; return; }
  if(count<36){ sSmall++; return; }
  if(used>=budget){ sBudget++; return; }
  used++;
  uni1f(l,dark);
  o_en(0x0BE2); o_blend(0x0302,0x0303); o_dmask(0);
  o_en(0x8037); polyofs(-2.0f,-4.0f);
  o_en(0x0B90); o_smask(0xff); o_sfunc(0x202,0,0xff); o_sop(0x1E00,0x1E00,0x1E02); // tiap piksel digelapkan sekali
  o_draw(mode,count,type,ix);
  nShadow++;
  uni1f(l,0.0f);
  if(!blendOn) o_dis(0x0BE2); o_blend(bSrc,bDst); o_dmask(1);
  if(!offsetOn) o_dis(0x8037);
  if(!stencilOn) o_dis(0x0B90);
  o_smask(sMask); o_sfunc(sFunc,sRef,sVal); o_sop(sFail,sZf,sZp);
}

#define H(n,h,o) {n,(void*)h,(void**)&o}
static struct { const char*name; void*hook; void**orig; } T[]={
  H("fopen",h_fopen,o_fopen), H("open",h_open,o_open), H("glShaderSource",h_src,o_src), H("glLinkProgram",h_link,o_link), H("glUseProgram",h_use,o_use),
  H("glEnable",h_en,o_en), H("glDisable",h_dis,o_dis), H("glBlendFunc",h_blend,o_blend), H("glDepthMask",h_dmask,o_dmask),
  H("glStencilFunc",h_sfunc,o_sfunc), H("glStencilOp",h_sop,o_sop), H("glStencilMask",h_smask,o_smask),
  H("glBindFramebuffer",h_fbo,o_fbo), H("glClear",h_clear,o_clear), H("glDrawElements",h_draw,o_draw),
};
#define NT (sizeof(T)/sizeof(T[0]))
static void got(uintptr_t base,const Elf64_Rela*r,size_t size,const Elf64_Sym*sym,const char*str){
  if(!r) return;
  long pg=sysconf(_SC_PAGESIZE);
  for(size_t i=0;i<size/sizeof(*r);i++){
    size_t s=ELF64_R_SYM(r[i].r_info); if(!s) continue;
    for(size_t h=0;h<NT;h++){
      if(strcmp(str+sym[s].st_name,T[h].name)) continue;
      void**slot=(void**)(base+r[i].r_offset);
      if(mprotect((void*)((uintptr_t)slot&~(uintptr_t)(pg-1)),pg,PROT_READ|PROT_WRITE)) continue;
      if(*slot!=T[h].hook){ *T[h].orig=*slot; *slot=T[h].hook; }
    }
  }
}
static int cb(struct dl_phdr_info*in,size_t sz,void*u){
  if(!in->dlpi_name||!strstr(in->dlpi_name,"libarm32_bridge")) return 0;
  uintptr_t base=in->dlpi_addr; const Elf64_Dyn*d=0;
  for(int i=0;i<in->dlpi_phnum;i++) if(in->dlpi_phdr[i].p_type==PT_DYNAMIC) d=(const void*)(base+in->dlpi_phdr[i].p_vaddr);
  const Elf64_Sym*sym=0; const char*str=0; const Elf64_Rela*rela=0,*plt=0; size_t rs=0,ps=0;
  for(;d&&d->d_tag!=DT_NULL;d++){ uintptr_t v=base+d->d_un.d_ptr;
    switch(d->d_tag){ case DT_SYMTAB:sym=(const void*)v;break; case DT_STRTAB:str=(const void*)v;break;
      case DT_RELA:rela=(const void*)v;break; case DT_RELASZ:rs=d->d_un.d_val;break;
      case DT_JMPREL:plt=(const void*)v;break; case DT_PLTRELSZ:ps=d->d_un.d_val;break; } }
  if(sym&&str){ got(base,rela,rs,sym,str); got(base,plt,ps,sym,str); }
  return 1;
}
extern int glGetUniformLocation(unsigned,const char*); extern void glUniform1f(int,float); extern void glPolygonOffset(float,float); extern void glClearStencil(int);
static void panel(void){
  jint (*vms)(JavaVM**,jsize,jsize*)=0; void*h=dlopen("libnativehelper.so",RTLD_NOW);
  if(h) vms=dlsym(h,"JNI_GetCreatedJavaVMs");
  JavaVM*vm=0; jsize n=0; JNIEnv*env=0;
  if(!vms||vms(&vm,1,&n)||!n||(*vm)->GetEnv(vm,(void**)&env,JNI_VERSION_1_6)){ LOG("panel: tidak dapat JavaVM"); return; }
  jclass at=(*env)->FindClass(env,"android/app/ActivityThread");
  jobject app=(*env)->CallStaticObjectMethod(env,at,(*env)->GetStaticMethodID(env,at,"currentApplication","()Landroid/app/Application;"));
  if(!app){ LOG("panel: aplikasi belum ada"); return; }
  jclass ctx=(*env)->FindClass(env,"android/content/Context"), cl=(*env)->FindClass(env,"java/lang/ClassLoader");
  jobject ld=(*env)->CallObjectMethod(env,app,(*env)->GetMethodID(env,ctx,"getClassLoader","()Ljava/lang/ClassLoader;"));
  jclass ov=(*env)->CallObjectMethod(env,ld,(*env)->GetMethodID(env,cl,"loadClass","(Ljava/lang/String;)Ljava/lang/Class;"),(*env)->NewStringUTF(env,"oprek.Overlay"));
  if((*env)->ExceptionCheck(env)||!ov){ (*env)->ExceptionClear(env); LOG("panel: kelas tidak ada"); return; }
  (*env)->CallStaticVoidMethod(env,ov,(*env)->GetStaticMethodID(env,ov,"start","(Landroid/app/Application;)V"),app);
  if((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env); else LOG("panel terpasang");
}
__attribute__((constructor)) static void start(void){
  panel();
  uni1f=glUniform1f; polyofs=glPolygonOffset; clearS=glClearStencil; o_uni=glGetUniformLocation;
  dl_iterate_phdr(cb,0);
  int ok=1; for(size_t h=0;h<NT;h++) if(!*T[h].orig){ ok=0; LOG("GAGAL kait %s",T[h].name); }
  LOG("terpasang: %s",ok?"lengkap":"tidak lengkap");
}
