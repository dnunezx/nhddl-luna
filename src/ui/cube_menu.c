#include "ui/animation.h"
/* Shared category menus with authored crystal rendering and portal effects. */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "ui/appearance.h"
#include "ui/cube_menu.h"
#include "ui/underground.h"
#define CUBE_PI 3.14159265359f
#define CUBE_PATH_COUNT 7
#define CUBE_SCENE_CAPACITY (LUNA_MENU_VISIBLE_ROWS+1)
#define CUBE_LIST_TOP 167
#define CUBE_LIST_BOTTOM 352
#define CUBE_SIDE 56.0f
#define CUBE_CAMERA_RATIO (CUBE_SIDE/40.0f)
typedef struct { float x,y,z; } CubeVec;
typedef struct {
  float entry,exit,time,moveAge,rowFrom,row;
  float scrollFrom,scroll,listTop,listStep,listLine;
  float cubeTop,cubeStep,cubeSide,contentOffsetX;
  float light[CUBE_SCENE_CAPACITY],lightFrom[CUBE_SCENE_CAPACITY],lightTarget[CUBE_SCENE_CAPACITY];
  float lightAge[CUBE_SCENE_CAPACITY],lightDuration[CUBE_SCENE_CAPACITY];
  float phase[CUBE_SCENE_CAPACITY],spinProgress[CUBE_SCENE_CAPACITY];
  float motionRemainder,motionFps;
  unsigned spinning;
  CubeVec cameraTarget;
  uint32_t lastMs;
  int selected,closing,entering;
  int itemCount,firstRow;
  float submenuAge;
  int submenuOpen,submenuDirection;
} CubeMenu;
enum { CUBE_SUBMENU_MS = 1440 };
static float cubeClamp(float v) { return fmaxf(0,fminf(1,v)); }
static float cubeSmooth(float t) {t=cubeClamp(t);return t*t*(3-2*t);}
static float cubeSin(float degrees) { return sinf(degrees*CUBE_PI/180); }
static CubeVec cubePosition(int i,float seconds) {
  float t=seconds*30,x=0,y=0,z=0;
  /* Six independent PSBBN-derived paths, spaced for larger LUNA crystals. */
  switch(i) {
    case 0:x=5.8f;y=3;z=-5.4f+1.5f*cubeSin(30+.1f*t);break;
    case 1:x=4+cubeSin(135+.2f*t);y=5;z=6.5f+cubeSin(60+.2f*t);break;
    case 2:x=3+cubeSin(-.1f*t);y=1.8f;z=2+cubeSin(90-.1f*t);break;
    case 3:x=11+2*cubeSin(.1f*t-130);y=.3f;z=18+2*cubeSin(30-.08f*t);break;
    case 4:x=4+cubeSin(.1f*t);y=-5.5f;z=13+3*cubeSin(.1f*t+90);break;
    case 5:x=9+1.2f*cubeSin(.1f*t+180);y=-5.7f-.6f*cubeSin(-.1f*t-30);z=6+3*cubeSin(.1f*t+270);break;
    case 6:x=3.5f+cubeSin(.08f*t);y=-2.2f+.5f*cubeSin(.1f*t);z=-3+cubeSin(.07f*t);break;
  }
  return (CubeVec){-25*x,25*y,25*z};
}
static CubeVec cubeRotation(int i,float seconds) {
  float t=seconds*30,x=0,y=0,z=0;
  switch(i) {
    case 0:x=.05f*t;y=-.15f*t;z=.1f*t;break;
    case 1:x=.05f*t;y=-.1f*t;z=45+.1f*t;break;
    case 2:x=45-.1f*t;y=.15f*t;z=.1f*t;break;
    case 3:x=.1f*t;y=45+.15f*t;z=-.05f*t;break;
    case 4:x=30+.1f*t;y=-.05f*t;z=.1f*t;break;
    case 5:x=.1f*t;y=.142f*t;z=.05f*t;break;
    case 6:x=25+.08f*t;y=-.12f*t;z=.06f*t;break;
  }
  return (CubeVec){x*CUBE_PI/180,y*CUBE_PI/180,z*CUBE_PI/180};
}
static float cubeListY(const CubeMenu *m,float row,float scroll) {
  return m->listTop+(row-scroll)*m->listStep;
}
static CubeVec cubeRowPosition(const CubeMenu *m,int row,float scroll) {
  CubeVec p=cubePosition(row%CUBE_PATH_COUNT,m->phase[row%CUBE_SCENE_CAPACITY]);
  if(m->listStep>0) {
    float depthScale=(500+p.z)/500;
    float center=m->cubeTop+(row-scroll)*m->cubeStep+m->listLine*.5f;
    p.x-=m->contentOffsetX*depthScale;
    p.y=(240-center)*depthScale;
  }
  return p;
}
/* top_list 0x883c/0xb708/0xb804: selection advances the existing motion
 * timer by 1000 times the change in native mode-6 progress. Evaluate its
 * stateful recurrence at the video cadence, retaining fractional ticks. */
static void cubeMotionStep(CubeMenu *m,float milliseconds) {
  float tick=1000/m->motionFps,seconds=1/m->motionFps;
  float coefficient=1/((3*m->motionFps-5)*.333333f+2.2f);
  m->motionRemainder+=milliseconds;
  while(m->motionRemainder>=tick) {
    m->motionRemainder-=tick;
    for(int i=0;i<CUBE_SCENE_CAPACITY;i++) {
      float boost=0;
      if(m->spinning&(1U<<i)) {
        float previous=m->spinProgress[i];
        /* Native 3000 ms exponent startup clamps its ramp factor to one. */
        m->spinProgress[i]+=(1-previous)*coefficient;
        boost=(m->spinProgress[i]-previous)*1000;
        if(boost<.5f) {m->spinning&=~(1U<<i);boost=0;}
      }
      m->phase[i]+=seconds*(1+boost);
    }
  }
}
static void cubeSpin(CubeMenu *m) {
  if(lunaAnimationInstant(LUNA_ANIM_MENU_MOVE)) {m->spinning=0;return;}
  int index=m->selected%CUBE_SCENE_CAPACITY;
  m->spinProgress[index]=0;
  m->spinning|=1U<<index;
}
static void cubeInit(CubeMenu *m,uint32_t now,int selected,float fps) {
  memset(m,0,sizeof(*m));m->lastMs=now;m->selected=selected;
  m->motionFps=fps;
  m->row=m->rowFrom=selected;m->moveAge=1000;
  for(int i=0;i<CUBE_SCENE_CAPACITY;i++) {m->lightTarget[i]=i==selected%CUBE_SCENE_CAPACITY;m->lightDuration[i]=150;}
  cubeSpin(m);
}
int uiMenuFirstRow(int first,int visible,int selected,int count) {
  if(count<=visible)return 0;
  if(first>count-visible)first=count-visible;
  if(selected<first)return selected;
  if(selected>=first+visible)return selected-visible+1;
  return first;
}
static void cubeSelect(CubeMenu *m,int selected,int count) {
  if(m->closing)return;
  if(m->listStep>0)m->firstRow=uiMenuFirstRow(m->firstRow,m->itemCount,selected,count);
  m->selected=selected;
  m->rowFrom=m->row;m->moveAge=0;
  m->scrollFrom=m->scroll;
  cubeSpin(m);
  for(int i=0;i<CUBE_SCENE_CAPACITY;i++) {
    m->lightFrom[i]=m->light[i];m->lightTarget[i]=i==selected%CUBE_SCENE_CAPACITY;
    m->lightAge[i]=0;m->lightDuration[i]=m->lightTarget[i]?150:200;
  }
}
static void cubeMove(CubeMenu *m,int count,int dir) {
  cubeSelect(m,(m->selected+dir+count)%count,count);
}
static void cubeScrollMove(CubeMenu *m,int count,int offset) {
  int next=m->selected+offset;
  if(next<0)next=0;
  if(next>=count)next=count-1;
  if(next==m->selected||m->closing)return;
  cubeSelect(m,next,count);
}
static void cubeClose(CubeMenu *m,int entering) {
  m->closing=1;m->entering=entering;m->exit=0;
  CubeVec p=cubeRowPosition(m,m->selected,m->firstRow);
  /* camera.bnx: lateral offset 96, vertical -4, near destination z+260.
   * Camera/root handedness is expressed in our projection coordinates. */
  m->cameraTarget=(CubeVec){-p.x-96*CUBE_CAMERA_RATIO,p.y-4*CUBE_CAMERA_RATIO,
      500+p.z-260*CUBE_CAMERA_RATIO};
}
static void cubeStep(CubeMenu *m,uint32_t now) {
  uint32_t dt=now-m->lastMs;m->lastMs=now;
  if(dt>250)return;
  m->entry=fminf(500,m->entry+lunaAnimationStep(LUNA_ANIM_MENU_ENTRY,dt,500));
  if(m->closing)m->exit+=lunaAnimationStep(m->entering?LUNA_ANIM_MENU_ENTRY:LUNA_ANIM_MENU_EXIT,dt,m->entering?1440:500);
  else if(!m->submenuOpen) {
    m->time+=dt*.001f;
    if(lunaAnimationEffects()>0)cubeMotionStep(m,dt);
  }
  if(m->submenuDirection) {
    m->submenuAge=fmaxf(0,fminf(CUBE_SUBMENU_MS,
        m->submenuAge+lunaAnimationStep(m->submenuDirection>0?LUNA_ANIM_MENU_ENTRY:LUNA_ANIM_MENU_EXIT,dt,CUBE_SUBMENU_MS)*m->submenuDirection));
    if(m->submenuAge==0||m->submenuAge==CUBE_SUBMENU_MS) {
      m->submenuDirection=0;
      if(m->submenuAge==0)m->submenuOpen=0;
    }
  }
  m->moveAge=fminf(150,m->moveAge+lunaAnimationStep(LUNA_ANIM_MENU_MOVE,dt,150));
  float u=cubeClamp(m->moveAge/150);
  m->row=m->rowFrom+(m->selected-m->rowFrom)*u;
  m->scroll=m->scrollFrom+(m->firstRow-m->scrollFrom)*u;
  for(int i=0;i<CUBE_SCENE_CAPACITY;i++) {
    m->lightAge[i]+=lunaAnimationStep(LUNA_ANIM_MENU_MOVE,dt,m->lightDuration[i]);
    float a=cubeClamp(m->lightAge[i]/m->lightDuration[i]);
    m->light[i]=m->lightFrom[i]+(m->lightTarget[i]-m->lightFrom[i])*a;
  }
}
#include "ui/view_internal.h"
#include "ui/pad.h"
#include "ui/language.h"
#include <libpad.h>
#include <dmaKit.h>
#include <unistd.h>
static int cubeBackdropOnly;
static int cubePageSceneOnly;
static LunaMenuCubes cubeMenuStyle;

void uiCubeMenuSetAppearance(const LunaMenuCubes *style) {
  cubeMenuStyle=*style;
}

#include "cube_draw.inc"

void uiCubeAppearancePreviewDraw(float opacity) {
  if (!cubeWorkReady || opacity <= 0) return;
  const float centerY = 314, side = 41, extent = 43;
  const char *const labels[] = {"Idle", "Selected"};
  const CubeVec camera = {0,0,0};
  const CubeVec angles = {.34f,.53f,.14f};
  const CubeVec size = {side,side,side};
  const GSTEST savedTest = *gsGlobal->Test;
  const uint64_t savedBlend = gsGlobal->PrimAlpha;
  const int savedAlpha = gsGlobal->PrimAlphaEnable, savedPabe = gsGlobal->PABE;
  const CubeGlass *savedScene = cubeRenderScene;
  gsKit_set_test(gsGlobal, GS_ZTEST_OFF);
  gsKit_set_test(gsGlobal, GS_ATEST_OFF);
  gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
  gsKit_set_primalpha(gsGlobal, GS_SETREG_ALPHA(0,1,0,1,0), 0);
  gsKit_prim_sprite(gsGlobal,cubeSX(98),cubeSY(271),cubeSX(442),cubeSY(375),6,
      glassPresetColor(2,4,8,(int)(128*opacity)));
  // The glass bends the same lines on each side so the finishes are comparable.
  for(int line=0;line<3;line++) {
    float y=centerY-13+line*12;
    gsKit_prim_sprite(gsGlobal,cubeSX(126),cubeSY(y),cubeSX(414),cubeSY(y+1.5f),6,
        cubeColor(94,120,154,.32f*opacity));
  }
  CubeGlass samples[2];
  const int order[2]={0,1};
  for(int selected=0;selected<2;selected++) {
    const float centerX=198+selected*144;
    samples[selected]=(CubeGlass){.position={320-centerX,240-centerY,0}, .depth=500, .side=side,
      .left=centerX-extent, .top=centerY-extent, .width=2*extent, .height=2*extent,
      .fade=opacity, .highlight=selected, .style=&cubeMenuStyle};
    cubeGlassBuildFaces(&samples[selected],angles,size,camera);
  }
  if(!crystalDrawScene(samples,order,2,camera,1,0)) {
    for(int i=0;i<2;i++)cubeGlassDraw(&samples[i],camera);
  }
  cubeRenderScene=savedScene;
  cubeRestoreGlassState();
  gsKit_set_primalpha(gsGlobal,savedBlend,savedPabe);
  gsGlobal->PrimAlphaEnable=savedAlpha;
  *gsGlobal->Test=savedTest;
  gsKit_set_test(gsGlobal,savedTest.ZTE?GS_ZTEST_ON:GS_ZTEST_OFF);
  gsKit_set_test(gsGlobal,savedTest.ATE?GS_ATEST_ON:GS_ATEST_OFF);
  for(int selected=0;selected<2;selected++) {
    const float centerX=198+selected*144;
    drawTextWindow((int)cubeSX(centerX-64),(int)cubeSY(349),(int)cubeSX(centerX+64),
        (int)cubeSY(375),7,cubeColor(222,235,251,opacity),ALIGN_HCENTER,lunaText(labels[selected]));
  }
}

static CubeMenu *activeCubeMenu;
static const LunaCubeHub *activeCubeHub;
static const LunaCubeSubmenu *activeCubeSubmenu;
static const char *activeCubeStatus;
static int activeCubeConfirm;
#include "cube_quick_glass.inc"

void uiCubeGenreBegin(void) {
  uiCubePanelGlassClose();
  cubeMaterialInit();
}
void uiCubeGenreEnd(void) { cubeMaterialClose(); }
void uiCubeGenreDraw(const LunaGenreCrystal *crystals,int count,float sceneScale) {
  /* Reuse the existing native-derived crystal material/geometry passes.
   * Existing hub construction, material choices and animation remain untouched. */
  GSTEST savedTest=*gsGlobal->Test;
  uint64_t savedBlend=gsGlobal->PrimAlpha;
  int savedAlpha=gsGlobal->PrimAlphaEnable,savedPabe=gsGlobal->PABE;
  gsKit_set_test(gsGlobal,GS_ZTEST_OFF);gsKit_set_test(gsGlobal,GS_ATEST_OFF);
  gsGlobal->PrimAlphaEnable=GS_SETTING_ON;
  cubeWorkReady=uiBorrowBackgroundWorkPages(cubeWork);
  cubeSceneScale=sceneScale;cubeSceneOffsetX=320*(1-sceneScale);cubeSceneOffsetY=240*(1-sceneScale);
  for(int i=0;i<count;i++) {
    const LunaGenreCrystal *c=&crystals[i];
    CubeGlass s={.style=&cubeMenuStyle};CubeVec camera={0,0,0};
    /* Original camera at Z=600; the shared adapter's camera is at Z=-500. */
    s.position=(CubeVec){-c->x,c->y,100-c->z};
    /* Native SetRot composes Ry*Rx*Rz. Express that same matrix in the
     * existing crystal renderer's Rz*Ry*Rx representation. */
    float cx=cosf(c->rx),sx=sinf(c->rx),cy=cosf(c->ry),sy=sinf(c->ry);
    float cz=cosf(c->rz),sz=sinf(c->rz);
    s.rotation=cubePrepareRotation((CubeVec){atan2f(sy*sz+cy*sx*cz,cy*cx),
        asinf(fmaxf(-1,fminf(1,sy*cz-cy*sx*sz))),atan2f(cx*sz,cy*cz+sy*sx*sz)});
    s.depth=600-c->z;s.highlight=c->highlight?.65f:.20f;
    /* Use Game Options' shared silver-blue reflections and white gloss
     * without the channel's extra blue tint or inactive-cube darkening.
     * Keep the genre-specific refraction animation enabled separately. */
    s.nativeTint=1;s.tint=(CubeVec){1,1,1};
    s.rff0=c->rff0;s.rff1=c->rff1;
    const float side=140,radius=side*.8660254038f;
    s.fade=c->alpha*cubeClamp((s.depth-16)/radius-1);
    if(s.fade<=0)continue;
    CubePoint center=cubeProject(s.position,camera);
    s.width=s.height=2*radius*500*sceneScale/fmaxf(16,s.depth-radius);
    s.left=fmaxf(0,center.x-s.width*.5f);s.top=fmaxf(0,center.y-s.height*.5f);
    float right=fminf(640,center.x+s.width*.5f),bottom=fminf(480,center.y+s.height*.5f);
    s.width=right-s.left;s.height=bottom-s.top;
    if(s.width<=0||s.height<=0)continue;
    for(int f=0;f<6;f++) {
      CubeGlassFace *face=&s.face[f];const float *n=cubeUnitMesh[f][0]+3;
      face->normal=cubeRotate((CubeVec){n[0],n[1],n[2]},&s.rotation);
      CubeVec fc={0};
      for(int j=0;j<4;j++) {
        const float *v=cubeUnitMesh[f][j];
        CubeVec q=cubeRotate((CubeVec){side*v[0],side*v[1],side*v[2]},&s.rotation);
        face->v[j]=(CubeVec){q.x+s.position.x,q.y+s.position.y,q.z+s.position.z};
        fc.x+=face->v[j].x*.25f;fc.y+=face->v[j].y*.25f;fc.z+=face->v[j].z*.25f;
      }
      face->front=face->normal.x*(-fc.x)+face->normal.y*(-fc.y)+face->normal.z*(-500-fc.z);
      if(face->front>0)s.visible|=1U<<f;
    }
    cubeGlassDraw(&s,camera);
  }
  cubeRestoreGlassState();
  cubeSceneScale=1;cubeSceneOffsetX=cubeSceneOffsetY=0;
  gsKit_set_primalpha(gsGlobal,savedBlend,savedPabe);gsGlobal->PrimAlphaEnable=savedAlpha;
  *gsGlobal->Test=savedTest;
  gsKit_set_test(gsGlobal,savedTest.ZTE?GS_ZTEST_ON:GS_ZTEST_OFF);
  gsKit_set_test(gsGlobal,savedTest.ATE?GS_ATEST_ON:GS_ATEST_OFF);
}

void uiCubeHubDrawBackdrop(void) {
  int saved=cubeBackdropOnly;
  cubeBackdropOnly=1;
  if(activeCubeMenu)cubeDraw(activeCubeMenu,activeCubeStatus,activeCubeConfirm,
                             activeCubeHub,activeCubeSubmenu);
  cubeBackdropOnly=saved;
}

void uiCubeHubPageDraw(const LunaCubePage *page,int selected,LunaCubePageFocus *focus) {
  int saved=cubePageSceneOnly;
  cubePageSceneOnly=1;
  uiCubeHubDrawBackdrop();
  cubePageSceneOnly=saved;
  gsKit_set_test(gsGlobal,GS_ZTEST_OFF);
  uiCubeSubmenuPageDraw(page,selected,focus,1);
}

static void cubeHubClose(void) {
  activeCubeMenu=NULL;activeCubeHub=NULL;activeCubeSubmenu=NULL;
  cubeMaterialClose();
}

int uiCubeHubLoop(int *selected,const char *status,const LunaCubeHub *hub) {
  static CubeMenu menu;
  if(!hub||!hub->labels||hub->count<1||(!hub->scrollable&&hub->count>LUNA_MENU_VISIBLE_ROWS))return -1;
  // Standalone lists use held repeats and page jumps. Category hubs keep wrapping.
  const int scrollShortcuts=hub->scrollable&&!hub->submenuCount;
  uiCubePanelGlassClose();
  int initial=*selected;
  if(initial<0||initial>=hub->count)initial=0;
  cubeInit(&menu,uiNowMs(),initial,gsGlobal->Mode==GS_MODE_PAL?50:60);
  menu.itemCount=uiMenuVisibleRows(hub->count);
  *selected=initial;
  menu.cubeSide=hub->roomierLayout?63.0f:CUBE_SIDE;
  menu.contentOffsetX=hub->roomierLayout?-7.0f:0;
  if(hub->scrollable) {
    const int top=(int)cubeSY(CUBE_LIST_TOP);
    const float unitsPerPixel=480.0f/gsGlobal->Height;
    menu.listTop=top*unitsPerPixel;
    menu.listLine=getFontLineHeight()*unitsPerPixel;
    menu.listStep=cubeLabelStep(menu.itemCount,top)*unitsPerPixel;
    // Share the scroll position while allowing separate crystal and label spacing.
    menu.cubeTop=hub->roomierLayout?126.0f:menu.listTop;
    menu.cubeStep=hub->roomierLayout?220.0f/(LUNA_MENU_VISIBLE_ROWS-1):menu.listStep;
    menu.firstRow=uiMenuFirstRow(0,menu.itemCount,initial,hub->count);
    menu.scroll=menu.scrollFrom=menu.firstRow;
  }
  cubeMaterialInit();
  crystalReady=uiBorrowCubeGlassMaps(&crystalBump,&crystalReflection,&crystalScratch);
  int previous=pollInput(),destination=-1,confirm=0;
  const LunaCubeSubmenu *submenu=NULL;
  int repeatHeld=0;uint32_t repeatAt=0;
  for(;;) {
    int wasSubmenuOpen=menu.submenuOpen;
    cubeStep(&menu,uiNowMs());
    if(wasSubmenuOpen&&!menu.submenuOpen) {
      if(submenu->end)submenu->end(submenu->context);
      submenu=NULL;
    }
    *selected=menu.selected;
    activeCubeMenu=&menu;activeCubeHub=hub;activeCubeSubmenu=submenu;
    activeCubeStatus=status;activeCubeConfirm=confirm;
    int sceneReady=cubeDraw(&menu,status,confirm,hub,submenu);
    gsKit_queue_exec(gsGlobal);gsKit_finish();gsKit_sync_flip(gsGlobal);usleep(1000);
    int held=pollInput(),input=held&~previous;previous=held;
    if(scrollShortcuts&&!menu.closing) {
      int directions=held&(PAD_UP|PAD_DOWN);uint32_t now=uiNowMs();
      if(directions!=repeatHeld){repeatHeld=directions;repeatAt=now+350;}
      else if(directions&&(int32_t)(now-repeatAt)>=0){input|=directions;repeatAt=now+100;}
    }
    if(menu.submenuOpen) {
      if(menu.submenuDirection)continue;
      int result=submenu->input(submenu->context,input);
      /* Resample after actions that may open a blocking dialog. Idle frames
       * keep their original sample so a new press cannot be swallowed. */
      if(input)previous=pollInput();
      if(result==LUNA_CUBE_SUBMENU_BACK)menu.submenuDirection=-1;
      else if(result==LUNA_CUBE_SUBMENU_DONE) {
        if(submenu->end)submenu->end(submenu->context);
        cubeHubClose();return menu.selected;
      }
      continue;
    }
    if(menu.closing) {
      if(menu.exit>=(menu.entering?1440:500)&&sceneReady) {cubeHubClose();return destination;}
      continue;
    }
    if(hub->input) {
      int result=hub->input(hub->context,input);
      if(input)previous=pollInput();
      if(result==LUNA_CUBE_SUBMENU_DONE) {cubeHubClose();return menu.selected;}
    }
    if(confirm) {
      if(input&(PAD_CIRCLE|PAD_TRIANGLE|PAD_START))confirm=0;
      else if(input&PAD_CROSS) {destination=menu.selected;cubeClose(&menu,1);}
    } else if(input&(PAD_CIRCLE|PAD_TRIANGLE|PAD_START)) {
      destination=-1;cubeClose(&menu,0);
    } else if(scrollShortcuts&&(input&(PAD_UP|PAD_LEFT|PAD_L1|PAD_L2)))
      cubeScrollMove(&menu,hub->count,input&PAD_L2?-menu.itemCount:-1);
    else if(scrollShortcuts&&(input&(PAD_DOWN|PAD_RIGHT|PAD_R1|PAD_R2)))
      cubeScrollMove(&menu,hub->count,input&PAD_R2?menu.itemCount:1);
    else if(input&(PAD_UP|PAD_LEFT|PAD_L1))cubeMove(&menu,hub->count,-1);
    else if(input&(PAD_DOWN|PAD_RIGHT|PAD_R1))cubeMove(&menu,hub->count,1);
    else if(input&PAD_CROSS) {
      if(menu.selected==hub->confirmRow)confirm=1;
      else if(menu.selected<hub->submenuCount&&hub->submenus&&
              hub->submenus[menu.selected].draw&&hub->submenus[menu.selected].input) {
        submenu=&hub->submenus[menu.selected];
        if(submenu->begin)submenu->begin(submenu->context);
        menu.submenuOpen=1;menu.submenuDirection=1;menu.submenuAge=0;
      }
      else {destination=menu.selected;cubeClose(&menu,1);}
    }
    *selected=menu.selected;
  }
}

int uiCubeSettingsLoop(int *selected,const char *status,
                       const LunaCubeSubmenu submenus[LUNA_SETTINGS_SUBMENU_COUNT]) {
  static const char *const labels[]={"Memory Cards","Storage",
    "Display","Defaults","PS2 IGR Return","About LUNA","Exit LUNA","Power Off"};
  static const int actions[]={LUNA_CUBE_VMC,LUNA_CUBE_STORAGE,
      LUNA_CUBE_DISPLAY,LUNA_CUBE_DEFAULTS,LUNA_CUBE_IGR_RETURN,
      LUNA_CUBE_ABOUT,LUNA_CUBE_EXIT,LUNA_CUBE_SHUTDOWN};
  const int count=sizeof(actions)/sizeof(actions[0]);
  const LunaCubeHub hub={.title="System Configuration",.labels=labels,.count=count,
    .submenus=submenus,.submenuCount=LUNA_SETTINGS_SUBMENU_COUNT,
    .confirmRow=count-1,.confirmText="Power off the console?",
    .logo=CUBE_LOGO_SETTINGS,.scrollable=1,.roomierLayout=1};
  int row=uiCubeHubLoop(selected,status,&hub);
  return row<0?LUNA_CUBE_BACK:actions[row];
}
