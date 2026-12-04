#include <SDL.h>
static Uint8 fake[SDL_NUM_SCANCODES];
static const Uint8 *fake_kbd(int *n) { if (n) *n = SDL_NUM_SCANCODES; return fake; }
#define SDL_GetKeyboardState fake_kbd
#include "input.c"
#include <assert.h>
/* Tests the rebinding logic in input.c against a fake keyboard (no window or real input needed). */
int main(void){
  const char *cfg="/tmp/spo_input_test/cap/sub/input.cfg";
  if (system("rm -rf /tmp/spo_input_test")) {}
  input_init(cfg);
  char k[48],p[48];
  input_binding_summary(4,k,sizeof k,p,sizeof p); printf("B before: key=[%s] pad=[%s]\n",k,p); fflush(stdout);
  assert(!strcmp(k,"Z")&&!strcmp(p,"south"));
  /* shoulder buttons / Q and W dodge (Left and Right) by default */
  { char k2[48],p2[48]; input_binding_summary(2,k2,sizeof k2,p2,sizeof p2); assert(!strcmp(k2,"Left/Q") && !strcmp(p2,"dpleft/lsleft/leftshoulder"));
    input_binding_summary(3,k2,sizeof k2,p2,sizeof p2); assert(!strcmp(k2,"Right/W") && !strcmp(p2,"dpright/lsright/rightshoulder")); }
  /* key held at begin must be ignored until released */
  fake[SDL_SCANCODE_RETURN]=1; input_capture_begin();
  assert(input_capture_poll(4,0)==0);
  fake[SDL_SCANCODE_RETURN]=0; assert(input_capture_poll(4,0)==0);
  fake[SDL_SCANCODE_SPACE]=1; assert(input_capture_poll(4,0)==1); fake[SDL_SCANCODE_SPACE]=0;
  input_binding_summary(4,k,sizeof k,p,sizeof p); printf("B after Space: key=%s pad=%s\n",k,p);
  assert(!strcmp(k,"Space")&&!strcmp(p,"south"));      /* pad binding untouched */
  assert(input_poll()==0); fake[SDL_SCANCODE_SPACE]=1; assert(input_poll()==0x8000); fake[SDL_SCANCODE_SPACE]=0;   /* B bit now on Space */
  fake[SDL_SCANCODE_Z]=1; assert(input_poll()==0); fake[SDL_SCANCODE_Z]=0;                                           /* old Z no longer B */
  /* Escape cancels and binds nothing */
  input_capture_begin(); fake[SDL_SCANCODE_ESCAPE]=1; assert(input_capture_poll(5,0)==-1); fake[SDL_SCANCODE_ESCAPE]=0;
  input_binding_summary(5,k,sizeof k,p,sizeof p); assert(!strcmp(k,"X"));
  /* menu button can be rebound too */
  input_capture_begin(); fake[SDL_SCANCODE_TAB]=1; assert(input_capture_poll(12,0)==1); fake[SDL_SCANCODE_TAB]=0;
  input_binding_summary(12,k,sizeof k,p,sizeof p); printf("menu: key=%s pad=%s\n",k,p); assert(!strcmp(k,"Tab")&&!strcmp(p,"guide/leftstick/rightstick"));
  /* add mode keeps what is there: LEFT (button 2) gets Q as well, its own key stays */
  input_capture_begin(); fake[SDL_SCANCODE_E]=1; assert(input_capture_poll(2,1)==1); fake[SDL_SCANCODE_E]=0;
  input_binding_summary(2,k,sizeof k,p,sizeof p); printf("left: key=%s pad=%s\n",k,p); assert(!strcmp(k,"Left/Q/E")&&!strcmp(p,"dpleft/lsleft/leftshoulder"));
  input_capture_begin(); fake[SDL_SCANCODE_E]=1; assert(input_capture_poll(2,1)==1); fake[SDL_SCANCODE_E]=0;   /* adding the same key again changes nothing */
  input_binding_summary(2,k,sizeof k,p,sizeof p); assert(!strcmp(k,"Left/Q/E"));
  fake[SDL_SCANCODE_E]=1; assert(input_poll()&0x0200); fake[SDL_SCANCODE_E]=0;      /* E now also presses Left */
  printf("--- saved file:\n"); if (system("cat /tmp/spo_input_test/cap/sub/input.cfg")) {}
  /* reload from the saved file in a fresh parse */
  input_init(cfg); input_binding_summary(4,k,sizeof k,p,sizeof p); assert(!strcmp(k,"Space")); printf("reloaded B key=%s\n",k);
  input_reset_bindings(); input_binding_summary(4,k,sizeof k,p,sizeof p); assert(!strcmp(k,"Z")); printf("after reset B key=%s\n",k);
  printf("ALL OK\n"); return 0; }
