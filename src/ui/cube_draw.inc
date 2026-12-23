#include "cube_glass.inc"
#include "cube_crystal.inc"
static MenuPromptTransition cubeFooterTransition;
static MenuPromptSnapshot cubeFooterDesired;
static int cubeFooterCollect;
void uiCubeSubmenuFooterDraw(const PromptBar *bar,float opacity) {
  if(cubeBackdropOnly)return;
  if(cubeFooterCollect) {
    cubeFooterDesired.count=bar->count>MENU_PROMPT_MAX?MENU_PROMPT_MAX:bar->count;
    cubeFooterDesired.hasNote=0;
    for(int i=0;i<cubeFooterDesired.count;i++) {
      snprintf(cubeFooterDesired.labels[i],sizeof(cubeFooterDesired.labels[i]),"%s",bar->items[i].label);
      cubeFooterDesired.items[i]=(ButtonPrompt){bar->items[i].icon,cubeFooterDesired.labels[i]};
    }
  } else drawMenuPromptBar(&cubeFooterTransition,(int)cubeSX(32),gsGlobal->Height-footerHeight+8,
      (int)cubeSX(608),gsGlobal->Height,7,FooterTextColor,*bar,opacity);
}
static void cubeMenuTextScaled(int left,int top,int right,int z,float scale,uint64_t color,
                               const char *text,int rightAligned) {
  if(!text||right<=left)return;
  const char *shown=text;
  char fitted[512];
  size_t length=strcspn(text,"\n");
  if(text[length]||length>=sizeof(fitted)||getLineDrawWidth(text)*scale>right-left) {
    if(getLineDrawWidth("...")*scale>right-left)return;
    size_t limit=length<sizeof(fitted)-4?length:sizeof(fitted)-4;
    int low=0,high=(int)limit;
    size_t best=0;
    while(low<=high) {
      int middle=low+(high-low)/2;
      size_t cut=(size_t)middle;
      while(cut&&((unsigned char)text[cut]&0xc0)==0x80)cut--;
      memcpy(fitted,text,cut);memcpy(fitted+cut,"...",4);
      if(getLineDrawWidth(fitted)*scale<=right-left){best=cut;low=middle+1;}
      else high=middle-1;
    }
    memcpy(fitted,text,best);memcpy(fitted+best,"...",4);shown=fitted;
  }
  int x=rightAligned?right-(int)ceilf(getLineDrawWidth(shown)*scale):left;
  drawTextLineScaled(x,top,right,z,scale,color,shown);
}
void uiCubeMenuTextDraw(int left,int top,int right,int z,uint64_t color,
                        const char *text,int rightAligned) {
  cubeMenuTextScaled(left,top,right,z,1,color,text,rightAligned);
}
static void cubeMenuHelpDrawAt(int left,int right,int y,uint64_t color,const char *text) {
  if(!text||!text[0])return;
  // Keep help at native font resolution; two lines still end above the footer.
  const float scale=1;
  int step=(int)ceilf(getFontLineHeight()*scale);
  char line[512];
  const char *rest=text;
  size_t length=strlen(text),cut=0;
  for(size_t i=0;i<length&&i<sizeof(line)-1;i++) {
    if(text[i]!=' '&&text[i]!='\n')continue;
    memcpy(line,text,i);line[i]=0;
    if(getLineDrawWidth(line)*scale>right-left)break;
    cut=i;
    if(text[i]=='\n')break;
  }
  if(getLineDrawWidth(text)*scale>right-left||strchr(text,'\n')) {
    if(cut) {
      memcpy(line,text,cut);line[cut]=0;
      cubeMenuTextScaled(left,y,right,7,scale,color,line,0);
      rest=text+cut+1;while(*rest==' ')rest++;
      y+=step;
    }
  }
  cubeMenuTextScaled(left,y,right,7,scale,color,rest,0);
}

void uiCubeMenuHelpDraw(int left,int right,uint64_t color,const char *text) {
  // Match Game Options: clear the pane's bottom rim and reserve two help lines.
  cubeMenuHelpDrawAt(left,right,(int)cubeSY(398),color,text);
}

static void cubeText(float cx,float y,uint64_t color,const char *text) {
  /* Use the active LUNA font at its native size, just like List view. */
  drawText((int)cubeSX(cx)-getLineWidth(text)/2,(int)cubeSY(y),6,
      (int)cubeSX(635),0,color,text);
}
static uint64_t cubeTextFade(uint64_t color,float opacity) {
  unsigned alpha=(unsigned)((color>>24)&255);
  return (color&~(0xffULL<<24))|((uint64_t)(alpha*cubeClamp(opacity))<<24);
}
void uiCubeOptionsFooterDraw(const char *action,float opacity) {
  ButtonPrompt prompts[]={{ICON_CIRCLE,lunaText("Back")},{ICON_CROSS,lunaText(action)}};
  PromptBar bar={NULL,prompts,2};
  drawPromptBarTransition(20,gsGlobal->Height-footerHeight+8,gsGlobal->Width-20,gsGlobal->Height,
      8,FooterTextColor,bar,bar,1,opacity);
}
void uiCubeOptionsFooterTransitionDraw(float libraryProgress,float pageProgress) {
  ButtonPrompt hub[]={{ICON_CIRCLE,lunaText("Back")},{ICON_CROSS,lunaText("Open")}};
  ButtonPrompt page[]={{ICON_CIRCLE,lunaText("Back")},{ICON_CROSS,lunaText("Change")}};
  PromptBar from=uiLibraryPrompts(1),to={NULL,hub,2};
  float progress=cubeClamp(libraryProgress);
  if(progress>=1) {
    from=to;to=(PromptBar){NULL,page,2};progress=pageProgress;
  }
  drawPromptBarTransition(20,gsGlobal->Height-footerHeight+8,gsGlobal->Width-20,gsGlobal->Height,
      8,FooterTextColor,from,to,progress,1);
}
void uiCubeSubmenuFocusDraw(int left,int top,int right,int bottom,float opacity) {
  gsKit_prim_sprite(gsGlobal,left,top,right,bottom,6,
      glassPresetColor(47,100,132,(int)(70*opacity)));
  uint64_t accent=getGlassColorPreset()==GLASS_COLOR_BLACK?
      cubeColor(200,200,200,opacity*.75f):glassPresetColor(112,208,255,(int)(96*opacity));
  gsKit_prim_sprite(gsGlobal,left,top,left+2,bottom,7,accent);
}
void uiCubeSubmenuPageDraw(const LunaCubePage *page,int selected,
                          LunaCubePageFocus *focus,float opacity) {
  int left=(int)cubeSX(32),right=(int)cubeSX(506),line=getFontLineHeight();
  int rowHeight=page->stackedValues?2*line:line;
  int step=rowHeight+line/3;
  int top=(int)cubeSY(127),bottom=(int)cubeSY(page->listBottom>0?page->listBottom:370);
  int tabTop=top;
  if(page->tabs && page->tabCount>0)top+=line+line/3+6;
  int visible=uiMenuVisibleRows(1+(bottom-top-rowHeight)/step);
  int first=uiMenuFirstRow(focus->selected<0?0:focus->first,visible,selected,page->count);
  int y=top+(selected-first)*step;
  uint32_t now=uiNowMs();
  unsigned duration=focus->glideMs>0?(unsigned)focus->glideMs:110;
  float progress=cubeClamp(lunaAnimationElapsed(LUNA_ANIM_MENU_MOVE,now-focus->startMs)/(float)duration);
  if(focus->selected<0||focus->first!=first) {
    focus->fromY=focus->toY=y*256;focus->selected=selected;focus->first=first;
  } else if(focus->selected!=selected) {
    focus->fromY+=(int)((focus->toY-focus->fromY)*
        lunaNavEase((int)(progress*1000)))/1000;
    focus->toY=y*256;focus->startMs=now;focus->selected=selected;progress=lunaAnimationInstant(LUNA_ANIM_MENU_MOVE)?1:0;
  }
  int focusY=(focus->fromY+(focus->toY-focus->fromY)*
      lunaNavEase((int)(progress*1000))/1000)/256;
  uint64_t ink=cubeTextFade(HeaderTextColor,opacity);
  uint64_t bright=cubeColor(240,250,255,opacity);
  drawTextWindow(left,(int)cubeSY(22),right,(int)cubeSY(22)+line,6,ink,
                 ALIGN_LEFT,lunaText(page->sectionTitle?page->sectionTitle:"System Configuration"));
  /* Subtitle pages need both header lines clear of the pane's top rim. */
  int titleY=(int)cubeSY(50);
  drawTextWindow(left,titleY,right,titleY+line,6,
                 cubeColor(255,255,255,opacity),ALIGN_LEFT,lunaText(page->title));
  if(page->subtitle) {
    uiCubeMenuTextDraw(left,(int)cubeSY(74),right,7,ink,page->subtitle,0);
  }
  /* The expanded crystal supplies the pane's glass and rim. */
  gsKit_prim_sprite(gsGlobal,cubeSX(22),cubeSY(99),cubeSX(518),cubeSY(383),5,
      glassPresetColor(5,13,34,(int)(48*opacity)));
  uiUndergroundPanelDraw(cubeSX(22),cubeSY(99),cubeSX(518),cubeSY(383),5,opacity);
  if(page->tabs && page->tabCount>0) {
    const int gap=32,padding=8;
    int width=(page->tabCount-1)*gap;
    for(int tab=0;tab<page->tabCount;tab++)
      width+=(int)ceilf(getLineDrawWidth(lunaText(page->tabs[tab])))+2*padding;
    int x=left+(right-left-width)/2;
    for(int tab=0;tab<page->tabCount;tab++) {
      const char *label=lunaText(page->tabs[tab]);
      int tabWidth=(int)ceilf(getLineDrawWidth(label))+2*padding;
      int active=tab==page->selectedTab;
      if(active && opacity>.01f)
        drawPSBBNFocusGlow(x+padding,tabTop,x+tabWidth-padding+18,x+tabWidth-padding);
      uiCubeMenuTextDraw(x+padding,tabTop,x+tabWidth-padding,7,
          active?bright:cubeColor(72,75,80,opacity),label,0);
      x+=tabWidth+gap;
    }
  }
  if(page->count>0)uiCubeSubmenuFocusDraw(left-4,focusY-1,right-10,
      focusY+rowHeight+2,opacity);
  int maxLabel=0,maxValue=0;
  if(!page->stackedValues&&page->value) {
    for(int row=first;row<page->count&&row<first+visible;row++) {
      const char *label=lunaText(page->label(page->context,row));
      int width=label?(int)ceilf(getLineDrawWidth(label)):0;
      if(width>maxLabel)maxLabel=width;
      const char *value=lunaText(page->value(page->context,row));
      width=value?(int)ceilf(getLineDrawWidth(value)):0;
      if(width>maxValue)maxValue=width;
    }
  }
  /* Equal eight-pixel insets inside the existing focus plate. */
  int textLeft=left+4,textRight=right-18;
  int content=textRight-textLeft;
  int valueSpace=(int)fminf(maxValue,fmaxf(content/2,content-maxLabel-16));
  int valueLeft=textRight-valueSpace;
  int nameRight=valueSpace?valueLeft-16:textRight;
  for(int row=first;row<page->count&&row<first+visible;row++) {
    const char *label=lunaText(page->label(page->context,row));
    const char *value=page->value?lunaText(page->value(page->context,row)):NULL;
    uint64_t color=row==selected?bright:ink;
    int rowY=top+(row-first)*step;
    uiCubeMenuTextDraw(textLeft,rowY,nameRight,7,color,label,0);
    if(value&&value[0]) {
      if(page->stackedValues) {
        uiCubeMenuTextDraw(textLeft+8,rowY+line,textRight,7,color,value,0);
      } else uiCubeMenuTextDraw(valueLeft,rowY,textRight,7,color,value,1);
    }
  }
  if(page->count==0)drawTextWindow(textLeft,top,textRight,top+line,7,ink,
                                  ALIGN_LEFT,lunaText("Nothing to show"));
  if(opacity>=.999f && page->count>=0)drawListScrollbar(right-6,top,top+(visible-1)*step+rowHeight,
                                     page->count,first,visible,7);
  const char *description=page->description&&page->count>0?
      page->description(page->context,selected):page->status;
  uiCubeMenuHelpDraw(left,(int)cubeSX(608),ink,lunaText(description));
  if(!page->libraryFooter) {
    ButtonPrompt prompts[]={{ICON_CROSS,lunaText(page->adjust?"Change":page->value?"Select":"Open")},
        {ICON_CIRCLE,lunaText("Back")}};
    uiCubeSubmenuFooterDraw(&(PromptBar){NULL,prompts,2},opacity);
  }
}
static int cubeLabelStep(int count,int top) {
  int line=getFontLineHeight();
  int step=line+line/3;
  if(count>1) {
    int fitStep=((int)cubeSY(CUBE_LIST_BOTTOM)-top-line)/(count-1);
    if(fitStep<step)step=fitStep;
  }
  return step;
}
static float cubeListVisibility(const CubeMenu *m,int row) {
  float slot=row-m->scroll;
  return cubeClamp(fminf(slot+1,m->itemCount-slot));
}
static void cubeDrawScrollingRows(const CubeMenu *m,const LunaCubeHub *hub,
                                  int first,int past,float opacity) {
  int left=(int)cubeSX(60+m->contentOffsetX),right=(int)cubeSX(300+m->contentOffsetX);
  int top=(int)roundf(cubeSY(m->listTop));
  int bottom=(int)roundf(cubeSY(cubeListY(m,m->itemCount,0)));
  int selectedY=(int)roundf(cubeSY(cubeListY(m,m->row,m->scroll)));
  int clipTop=top-getFontLineHeight()/2;
  gsKit_set_scissor(gsGlobal,GS_SETREG_SCISSOR(0,gsGlobal->Width-1,clipTop,bottom-1));
  const char *selectedLabel=hub->labels[m->selected];
  if(!hub->literalLabels)selectedLabel=lunaText(selectedLabel);
  if(opacity>.01f)drawPSBBNFocusGlow(left,selectedY,right,
      left+(int)ceilf(getLineDrawWidth(selectedLabel)));
  for(int row=first;row<past;row++) {
    int selected=row==m->selected;
    float alpha=opacity*cubeListVisibility(m,row)*(selected?1:.65f);
    const char *label=hub->literalLabels?hub->labels[row]:lunaText(hub->labels[row]);
    int y=(int)roundf(cubeSY(cubeListY(m,row,m->scroll)));
    uint64_t color=selected?GS_SETREG_RGBA(0xF0,0xFA,0xFF,0x80):HeaderTextColor;
    uiCubeMenuTextDraw(left,y,right-12,6,cubeTextFade(color,alpha),label,0);
  }
  gsKit_set_scissor(gsGlobal,GS_SETREG_SCISSOR(0,gsGlobal->Width-1,0,gsGlobal->Height-1));
  if(opacity>.01f)drawListScrollbar((int)cubeSX(36+m->contentOffsetX),top,bottom,hub->count,
      (int)roundf(m->scroll),m->itemCount,6);
}
static int cubeDraw(CubeMenu *m,const char *status,int confirming,const LunaCubeHub *hub,const LunaCubeSubmenu *submenu) {
  const char *const *labels=hub->labels;
  gsKit_clear(gsGlobal,BGColor);gsKit_TexManager_nextFrame(gsGlobal);
  GSTEST savedTest=*gsGlobal->Test;uint64_t savedBlend=gsGlobal->PrimAlpha;
  int savedAlpha=gsGlobal->PrimAlphaEnable,savedPabe=gsGlobal->PABE;
  gsKit_set_test(gsGlobal,GS_ZTEST_OFF);
  int sceneReady=1;
  if(hub->background)sceneReady=hub->background(hub->context,m->closing);
  else drawSharedLibraryBackground(uiNowMs());
  gsKit_set_test(gsGlobal,GS_ZTEST_OFF);gsKit_set_test(gsGlobal,GS_ATEST_OFF);
  gsGlobal->PrimAlphaEnable=GS_SETTING_ON;
  gsKit_set_primalpha(gsGlobal,GS_SETREG_ALPHA(0,1,0,1,0),0);
  float entry=cubeClamp(m->entry/500);
  float overall=entry*(m->entering?1-cubeClamp((m->exit-1140)/300):1-cubeClamp(m->exit/500));
  float text=overall*(m->entering?1-cubeClamp(m->exit/200):1);
  if(m->submenuOpen)text*=1-cubeSmooth(m->submenuAge/(CUBE_SUBMENU_MS*.6f));
  CubeVec camera={0,0,0};
  float submenuProgress=m->submenuOpen?m->submenuAge/CUBE_SUBMENU_MS:0;
  if(m->entering) {
    /* LUNA easing adaptation. The native two-manager blend is not yet
     * recovered; preserve its 1200/1440 ms camera/exit timing landmarks. */
    float t=cubeClamp(m->exit/1200),u=1-powf(1-t,3);
    camera=(CubeVec){m->cameraTarget.x*u,m->cameraTarget.y*u,m->cameraTarget.z*u};
  }
  cubeSceneScale=1;
  cubeSceneOffsetX=cubeSceneOffsetY=0;
  int firstRow=0,pastRow=m->itemCount;
  if(hub->scrollable) {
    firstRow=(int)m->scroll;
    pastRow=(int)ceilf(m->scroll)+m->itemCount;
    if(pastRow>hub->count)pastRow=hub->count;
  }
  int sceneCount=pastRow-firstRow;
  int portal=m->submenuOpen?m->selected-firstRow:-1;
  CubeGlass scene[CUBE_SCENE_CAPACITY];int order[CUBE_SCENE_CAPACITY];
  for(int i=0;i<sceneCount;i++) {
    int row=firstRow+i;
    float fade=overall;
    if(hub->scrollable&&i!=portal)fade*=cubeListVisibility(m,row);
    if(m->submenuOpen&&row!=m->selected)fade*=1-cubeSmooth(submenuProgress);
    if(m->entering&&row!=m->selected)fade*=1-cubeClamp(m->exit/1000);
    cubeGlassBuild(&scene[i],row,m,camera,fade);order[i]=i;
  }
  for(int i=1;i<sceneCount;i++) {
    int index=order[i],j=i;
    while(j>0&&scene[order[j-1]].depth<scene[index].depth){order[j]=order[j-1];j--;}
    order[j]=index;
  }
  int focus=m->selected-firstRow;
  /* Hand the expanding crystal back to the full-size glass pane by the
   * existing text reveal. Other rows keep their material as they fade. */
  float pane=cubeSmooth(submenuProgress/.28f);
  crystalHub=1;
  int crystal=submenuProgress<1 && (!m->submenuOpen || (portal>=0 && portal<sceneCount)) &&
      crystalDrawScene(scene,order,sceneCount,camera,focus,pane);
  crystalHub=0;
  if(!crystal) {
    for(int i=0;i<sceneCount;i++) {
      if(order[i]==portal)continue;
      cubeGlassDraw(&scene[order[i]],camera);
    }
  }
  if(m->submenuOpen && (!crystal || pane>0)) {
    // A quick open can select a crystal before it enters the scrolling window.
    if(portal<0||portal>=sceneCount) {
      portal=0;
      cubeGlassBuild(&scene[portal],m->selected,m,camera,overall);
    }
    // The crystal pass owns the cube material. The revealed panel uses
    // neutral glass under the interface palette, even in the fallback path.
    if(crystal)scene[portal].fade*=pane;
    if(crystal || pane>=1)scene[portal].style=NULL;
    else scene[portal].paneMix=pane;
    cubeGlassDraw(&scene[portal],camera);
  }
  cubeRestoreGlassState();
  if(!cubePageSceneOnly) {
  /* Leave extra clearance for the wordmark's left edge on a CRT. */
  float logoX=fmaxf(56,60+m->contentOffsetX);
  if(hub->logo==CUBE_LOGO_CLASSIC)
    drawGameOptionsLogo(cubeSX(logoX),cubeSY(20),cubeSX(78),6,cubeColor(185,210,235,text));
  else if(hub->logo!=CUBE_LOGO_DEFAULT)
    drawSettingsLunaLogo(cubeSX(logoX-39),cubeSY(20),6,cubeColor(185,210,235,text),
                         hub->logo==CUBE_LOGO_SETTINGS_THEMED);
  else
    drawLunaLogo(cubeSX(logoX),cubeSY(20),cubeSX(78),6,cubeColor(185,210,235,text));
  uiCubeMenuTextDraw((int)cubeSX(60+m->contentOffsetX),(int)cubeSY(128),
      (int)cubeSX(310+m->contentOffsetX),6,
      cubeColor(255,255,255,text),lunaText(hub->title),0);
  if(status)cubeText(320+m->contentOffsetX,53,cubeColor(215,229,244,text),status);
  if(hub->subtitle && (!hub->drawSubtitle ||
      !hub->drawSubtitle(hub->context,cubeSX(168),cubeSY(44),cubeSX(472),cubeSY(124),text)))
    drawTextWindow((int)cubeSX(25),(int)cubeSY(65),(int)cubeSX(615),
      (int)cubeSY(112),6,cubeColor(215,229,244,text),ALIGN_HCENTER,hub->subtitle);
  if(hub->scrollable)cubeDrawScrollingRows(m,hub,firstRow,pastRow,text);
  else {
  const int listTop=(int)cubeSY(CUBE_LIST_TOP);
  const int rowStep=cubeLabelStep(m->itemCount,listTop);
  const int listLeft=(int)cubeSX(60),rowRight=(int)cubeSX(300);
  const char *selectedLabel=hub->literalLabels?labels[m->selected]:lunaText(labels[m->selected]);
  const int selectedLeft=listLeft;
  int textRight=selectedLeft+(int)ceilf(getLineDrawWidth(selectedLabel));
  if(textRight>rowRight-12)textRight=rowRight-12;
  if(text>.01f)drawPSBBNFocusGlow(selectedLeft,(int)(listTop+rowStep*m->row),rowRight,textRight);
  for(int i=0;i<m->itemCount;i++) {
    float alpha=text*(i==m->selected?1:.65f);
    const char *label=hub->literalLabels?labels[i]:lunaText(labels[i]);
    uint64_t color=i==m->selected?GS_SETREG_RGBA(0xF0,0xFA,0xFF,0x80):HeaderTextColor;
    uiCubeMenuTextDraw(listLeft,listTop+rowStep*i,rowRight-12,6,
        cubeTextFade(color,alpha),label,0);
  }
  }
  ButtonPrompt prompts[]={{ICON_CROSS,lunaText("Open")},
      {ICON_CIRCLE,lunaText("Back")}};
  ButtonPrompt confirm[]={{ICON_CROSS,lunaText("Confirm")},{ICON_CIRCLE,lunaText("Cancel")}};
  if(confirming&&hub->confirmText)
    cubeText(175+m->contentOffsetX,365,
        cubeColor(240,250,255,text),lunaText(hub->confirmText));
  else if(hub->description) {
    const char *description=hub->description(hub->context,m->selected);
    uiCubeMenuHelpDraw((int)cubeSX(32),(int)cubeSX(608),cubeColor(190,211,232,text),lunaText(description));
  }
  cubeFooterCollect=!hub->libraryFooter&&!cubeBackdropOnly;
  if(cubeFooterCollect) {
    if(hub->footer)hub->footer(hub->context,overall);
    else uiCubeSubmenuFooterDraw(&(PromptBar){NULL,confirming?confirm:prompts,2},overall);
  }
  if(m->submenuOpen&&submenu) {
    float opacity=cubeSmooth((m->submenuAge/CUBE_SUBMENU_MS-.28f)/.72f);
    if(opacity>0)submenu->draw(submenu->context,opacity);
  }
  if(cubeFooterCollect)drawMenuPromptBar(&cubeFooterTransition,(int)cubeSX(32),gsGlobal->Height-footerHeight+8,
      (int)cubeSX(608),gsGlobal->Height,7,FooterTextColor,
      (PromptBar){NULL,cubeFooterDesired.items,cubeFooterDesired.count},overall);
  cubeFooterCollect=0;
  // One footer owns the whole handoff, independent of the scene's text fades.
  if(hub->libraryFooter && !cubeBackdropOnly) {
    float pageProgress=cubeSmooth((submenuProgress-.28f)/.72f);
    if(hub->footer)hub->footer(hub->context,pageProgress);
    else uiCubeOptionsFooterTransitionDraw(overall,pageProgress);
  }
  }
  cubeSceneScale=1;cubeSceneOffsetX=cubeSceneOffsetY=0;
  gsKit_set_primalpha(gsGlobal,savedBlend,savedPabe);gsGlobal->PrimAlphaEnable=savedAlpha;
  *gsGlobal->Test=savedTest;gsKit_set_test(gsGlobal,GS_ZTEST_ON);
  return sceneReady;
}
