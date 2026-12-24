// The five formations orbit a point on the Nexus seven-row depth plane.
// Turn their local X/Z axes toward the camera so both sides have room.
// Distances stay in world units through projection, with no edge clamps.
#define CUBE_ROAM_TOP 20.0f
#define CUBE_ROAM_BOTTOM 378.0f
static CubeVec cubeWorldPosition(const CubeMenu *m,float x,float y,float z) {
  // Reserve labels and subtitles by sizing the formation at its nearest plane.
  float halfHeight=(CUBE_ROAM_BOTTOM-m->roamTop)*.5f;
  float centerY=m->roamTop+halfHeight;
  float height=(halfHeight*.44f-24)/55;
  return (CubeVec){-(94+.9682458f*x+.25f*z),
      (240-centerY)*.44f+height*y,-170-.25f*x+.9682458f*z};
}

static float cubeMotionSide(const CubeMenu *m) {
  // top_list 0x9a24. Read the live preset even while the hub is open.
  return cubeMenuStyle.motion==LUNA_CUBE_MOTION_ORIGINAL?m->cubeSide:25.0f;
}

/* Nexus top_list 0xbf54 and 0xca48. Position and rotation share one
 * timer per object. Angles are in degrees before SetRot. */
typedef struct {
  float x,z,amplitude,angle,rate;
  CubeVec start,spin;
} NexusPath;
static const NexusPath nexusPaths[10]={
  {    0,   1,-1.5f,30,  .1f,{ 0, 0, 0},{ .05f,-.15f,  .1f}},
  { 1.2f,   4,    1,60,  .2f,{ 0, 0,45},{ .05f, -.1f,  .1f}},
  {    2,  -5,-2.5f,90, -.1f,{45, 0, 0},{ -.1f, .15f,  .1f}},
  {-1.8f,4.5f,   -1,30,-.08f,{ 0,45, 0},{  .1f, .15f,-.05f}},
  { 2.5f,3.5f,   -2, 0,  .1f,{30, 0, 0},{  .1f,-.05f,  .1f}},
  {    0,1.5f,-2.5f,30,  .1f,{ 0, 0, 0},{  .1f, .14f, .05f}},
  {-2.5f,  -4,    3,60,  .2f,{ 0, 0, 0},{ .12f, .15f,  .1f}},
  { 1.5f,1.5f,    1,90, -.1f,{ 0,45,45},{  .1f,  .1f,  .1f}},
  {-1.5f,   5,-1.5f,30,-.08f,{45, 0, 0},{ -.1f, .15f,  .1f}},
  { 5.5f,  -2,   -2,90,  .1f,{ 0,45, 0},{  .1f, .15f,-.05f}}
};
static const NexusPath *cubeNexusPath(const CubeMenu *m,int row,float *t) {
  int slot=row%NEXUS_TIMER_COUNT;
  // 0xb5d0..0xb658: normalized 1,000,000 ms linear timer times 36,000.
  *t=m->phase[slot]*36;
  return &nexusPaths[(m->nexusOffset+slot)%10];
}
static CubeVec cubeNexusRotation(const CubeMenu *m,int row) {
  float t;
  const NexusPath *p=cubeNexusPath(m,row,&t);
  // Disp2D faces the camera, reversing the local X and Z axes in LUNA.
  return (CubeVec){-(p->start.x+p->spin.x*t)*CUBE_PI/180,
                   (p->start.y+p->spin.y*t)*CUBE_PI/180,
                   -(p->start.z+p->spin.z*t)*CUBE_PI/180};
}
static CubeVec cubeNexusPosition(const CubeMenu *m,int row,float scroll) {
  // 0xbc80: menus with 1..3 items share a layout, as do all with 8+.
  static const struct {float x,y,z,scale;} layouts[]={
    {195,5,230,15},{195,-5,220,18},{195,-15,205,20.5f},
    {200,-15,185,22.5f},{202.5f,-15,170,24},{205,-15,150,25}
  };
  int n=m->totalRows<3?0:m->totalRows>8?5:m->totalRows-3;
  float t;
  const NexusPath *p=cubeNexusPath(m,row,&t);
  float scale=layouts[n].scale;
  float dz=scale*(p->z+p->amplitude*cubeSin(p->angle+p->rate*t));
  /* top_list 0xe84, 0x113c and 0x13a4: a titled, left-aligned list
   * reserves 4..7 row intervals and a title band on the 640x480 screen.
   * Keep the full depth for cubeProject's 500-unit focal distance. */
  int intervals=m->totalRows<=5?4:m->totalRows>=8?7:m->totalRows-1;
  float pitch=.0583f*480;
  float originY=(.5f+.0875f*.5f)*480-intervals*pitch*.5f;
  float x=.275f*640+layouts[n].x+p->x*scale;
  float y=originY+layouts[n].y+(row-scroll)*pitch;
  return (CubeVec){320-x,240-y,-(layouts[n].z+dz)};
}

static CubeVec cubePosition(int i,float seconds) {
  float t=seconds*30,x=0,y=0,z=0;
  /* Seven independent PSBBN-derived paths, spaced for larger LUNA crystals. */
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
static CubeVec cubeOriginalPosition(const CubeMenu *m,int row,float scroll) {
  CubeVec p=cubePosition(row%CUBE_PATH_COUNT,m->phase[row%CUBE_SCENE_CAPACITY]);
  if(m->cubeStep>0) {
    float depthScale=(500+p.z)/500;
    float center=m->cubeTop+(row-scroll)*m->cubeStep+m->listLine*.5f;
    p.x-=m->contentOffsetX*depthScale;
    p.y=(240-center)*depthScale;
  }
  return p;
}

static int cubeFormationSlot(int row) {
  // Zero Gravity uses the slot itself for position, independent of scroll.
  // A row entering the eight-item window needs a path distinct from the one leaving.
  return row%(cubeMenuStyle.motion==LUNA_CUBE_MOTION_ZERO_GRAVITY?
             CUBE_DRAW_CAPACITY:CUBE_SCENE_CAPACITY);
}

static CubeVec cubeFormationRotation(const CubeMenu *m,int row) {
  if(cubeMenuStyle.motion==LUNA_CUBE_MOTION_NEXUS)return cubeNexusRotation(m,row);
  int i=cubeFormationSlot(row);
  float t=m->time*(1.10f*6.63f/16.54f);
  return (CubeVec){.42f+i*.53f+t*(.11f+.019f*i),
      .65f+i*.81f+t*((i&1)?-.23f:.17f),i*.39f+t*(.08f+.015f*i)};
}

// Carry the current attraction through repeat input, independently of label timing.
static float cubeAttraction(const CubeMenu *m,int row,float progress) {
  int slot=row-m->magnetFirst;
  float from=slot>=0 && slot<CUBE_MAGNET_CAPACITY?m->magnetFrom[row%CUBE_MAGNET_CAPACITY]:0;
  return from+((row==m->selected)-from)*progress;
}

static CubeVec cubeFormationPosition(const CubeMenu *m,int row,float scroll,int settled) {
  if(cubeMenuStyle.motion==LUNA_CUBE_MOTION_ORIGINAL)return cubeOriginalPosition(m,row,scroll);
  if(cubeMenuStyle.motion==LUNA_CUBE_MOTION_NEXUS)return cubeNexusPosition(m,row,scroll);
  int i=cubeFormationSlot(row);
  float slot=row-scroll,level=slot-(m->itemCount-1)*.5f;
  // A fading edge row continues around the curve at the end row's height.
  float heightLevel=fminf(3,fmaxf(-3,level));
  float phase=2*CUBE_PI*slot/m->itemCount;
  // A subtitle shortens vertical travel, especially for free-floating paths.
  float inset=(m->roamTop-CUBE_ROAM_TOP)/(144-CUBE_ROAM_TOP);
  float x=0,y=0,z=0;
  // Rates in radians per second, calibrated after projection for each path.
  switch(cubeMenuStyle.motion) {
    case LUNA_CUBE_MOTION_LUNAR_ORBIT: {
      // Tilt the ellipse into depth, then bank it across the menu.
      float a=phase+.35f+m->time*(.0145f+.0006f*inset);
      float u=55*cosf(a),v=124*sinf(a);
      float tilt=1.08f+.045f*((i%3)-1);
      float lift=v*cosf(tilt);
      x=.96f*u+.28f*lift;
      y=14-.28f*u+.96f*lift;
      z=v*sinf(tilt);
      break;
    }
    case LUNA_CUBE_MOTION_DNA: {
      // Opposite helical strands share one gently rocking vertical axis.
      float a=2.46f+m->time*.0219f+.88f*level+(row&1)*CUBE_PI;
      float tilt=.115f*sinf(m->time*.016f);
      float u=52*cosf(a),v=-18*heightLevel;
      x=u*cosf(tilt)-v*sinf(tilt);
      y=u*sinf(tilt)+v*cosf(tilt);
      z=91*sinf(a);
      break;
    }
    case LUNA_CUBE_MOTION_ZERO_GRAVITY: {
      // Each crystal follows independent smooth oscillations on three axes.
      static const struct {float x,y,z;} start[CUBE_DRAW_CAPACITY]={
        {-.95f,1.1f,1.1f},{.46f,1.9f,2.2f},{1.6f,.28f,.2f},{-.07f,.12f,3.1f},
        {-1.45f,-.45f,4.1f},{-.48f,-1.5f,5.3f},{.96f,-1.1f,2.8f},{1.2f,.7f,4.6f},
        {.22f,-.49f,1.8f}
      };
      float t=m->time*(.016f+.0025f*inset);
      float a=start[i].x+t*(.81f+.053f*i);
      float b=start[i].y+t*(1.18f-.061f*i);
      float c=start[i].z+t*(.91f+.043f*i);
      z=106*sinf(c);
      x=(48+.14f*z)*sinf(a)+5*cosf(b);
      y=(57+.12f*z)*sinf(b)+5*cosf(a);
      break;
    }
    case LUNA_CUBE_MOTION_WAVE: {
      // A crest travels down the list, with a second ripple running across it.
      float a=2.78f+1.09f*level-m->time*.023f;
      float b=.67f*level+m->time*.016f;
      x=48*sinf(a)+10*cosf(b);
      y=-17*heightLevel-7*sinf(a)+4*sinf(b);
      z=-100*cosf(a)+9*sinf(b);
      break;
    }
    case LUNA_CUBE_MOTION_MAGNETIC: {
      float u=settled?1:cubeSmooth(m->magnetProgress);
      float weight=cubeAttraction(m,row,u);
      int prev=row-1,next=row+1;
      if(m->totalRows==m->itemCount) {
        if(prev<0)prev=m->itemCount-1;
        if(next==m->itemCount)next=0;
      }
      float pull=fmaxf(cubeAttraction(m,prev,u),cubeAttraction(m,next,u));
      float t=m->time*(.0185f+.001f*inset);
      // Close neighbors spiral inward. The released crystal eases back out.
      float radius=(1-weight)*(1-.20f*pull);
      float bend=phase+1.15f+t+.38f*weight;
      x=7*sinf(t)+radius*53*cosf(bend);
      y=10+5*sinf(t)+radius*56*sinf(bend);
      z=radius*92*sinf(bend+.38f)-(108+9*sinf(t))*weight;
      break;
    }
  }
  return cubeWorldPosition(m,x,y,z);
}
