#include <android_native_app_glue.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <zlib.h>
#include <algorithm>
#include "audio_engine.h"
#define CHECK(x) do{XrResult r_=(x);if(XR_FAILED(r_)){__android_log_print(ANDROID_LOG_ERROR,"manor","%s: %d",#x,(int)r_);abort();}}while(0)

struct M{float m[16];};
static M operator*(const M&a,const M&b){M r{};for(int c=0;c<4;c++)for(int w=0;w<4;w++)for(int k=0;k<4;k++)r.m[c*4+w]+=a.m[k*4+w]*b.m[c*4+k];return r;}
static M ident(){return {{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};}
static M tr(float x,float y,float z){M r=ident();r.m[12]=x;r.m[13]=y;r.m[14]=z;return r;}
static M rot(int ax,float a){M r=ident();int i=(ax+1)%3,j=(ax+2)%3;float c=cosf(a),s=sinf(a);r.m[i*4+i]=c;r.m[i*4+j]=s;r.m[j*4+i]=-s;r.m[j*4+j]=c;return r;}
static M view(XrQuaternionf q,float px,float py,float pz){
 float x=q.x,y=q.y,z=q.z,w=q.w;
 M v={{1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),0, 2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),0, 2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y),0, 0,0,0,1}};
 return v*tr(-px,-py,-pz);}
static M proj(XrFovf f){float l=tanf(f.angleLeft),r=tanf(f.angleRight),u=tanf(f.angleUp),d=tanf(f.angleDown),n=.05f,z=400;
 M p{};p.m[0]=2/(r-l);p.m[5]=2/(u-d);p.m[8]=(r+l)/(r-l);p.m[9]=(u+d)/(u-d);p.m[10]=-(z+n)/(z-n);p.m[11]=-1;p.m[14]=-2*z*n/(z-n);return p;}

struct Mesh{int tex,group,n;float p[10];const char*data;GLuint vao;};
struct Eye{XrSwapchain sc;int w,h;std::vector<XrSwapchainImageOpenGLESKHR> img;GLuint depth;};

static const char*VS="#version 300 es\nuniform mat4 mvp;layout(location=0)in vec3 p;layout(location=1)in vec2 t;layout(location=2)in vec3 c;out vec2 uv;out vec3 col;out float d;void main(){uv=t;col=c;gl_Position=mvp*vec4(p,1.);d=gl_Position.w;}";
static const char*FS="#version 300 es\nprecision highp float;uniform sampler2D s;uniform float fog,flash;in vec2 uv;in vec3 col;in float d;out vec4 o;void main(){vec4 t=texture(s,uv);if(t.a<.5)discard;float f=exp(-pow(d*fog,2.));vec3 c=mix(vec3(.48,.25,.39),t.rgb*col,f);o=vec4(mix(c,vec3(1.),flash),1.);}";

static bool running=false,quit=false;

void android_main(android_app*app){
 JNIEnv*env;app->activity->vm->AttachCurrentThread(&env,nullptr);
 PFN_xrInitializeLoaderKHR initLoader=nullptr;
 CHECK(xrGetInstanceProcAddr(XR_NULL_HANDLE,"xrInitializeLoaderKHR",(PFN_xrVoidFunction*)&initLoader));
 XrLoaderInitInfoAndroidKHR li{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};li.applicationVM=app->activity->vm;li.applicationContext=app->activity->clazz;
 CHECK(initLoader((XrLoaderInitInfoBaseHeaderKHR*)&li));
 const char*ext[]={XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
 XrInstanceCreateInfoAndroidKHR ai{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};ai.applicationVM=app->activity->vm;ai.applicationActivity=app->activity->clazz;
 XrInstanceCreateInfo ic{XR_TYPE_INSTANCE_CREATE_INFO};ic.next=&ai;ic.enabledExtensionCount=2;ic.enabledExtensionNames=ext;
 strcpy(ic.applicationInfo.applicationName,"Kawaii Manor");ic.applicationInfo.apiVersion=XR_API_VERSION_1_0;
 XrInstance inst;CHECK(xrCreateInstance(&ic,&inst));
 XrSystemGetInfo sg{XR_TYPE_SYSTEM_GET_INFO};sg.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;XrSystemId sys;CHECK(xrGetSystem(inst,&sg,&sys));
 PFN_xrGetOpenGLESGraphicsRequirementsKHR req=nullptr;
 CHECK(xrGetInstanceProcAddr(inst,"xrGetOpenGLESGraphicsRequirementsKHR",(PFN_xrVoidFunction*)&req));
 XrGraphicsRequirementsOpenGLESKHR gr{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};CHECK(req(inst,sys,&gr));

 EGLDisplay dpy=eglGetDisplay(EGL_DEFAULT_DISPLAY);eglInitialize(dpy,nullptr,nullptr);
 const EGLint ca[]={EGL_RENDERABLE_TYPE,0x40,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
 EGLConfig cfg;EGLint num;eglChooseConfig(dpy,ca,&cfg,1,&num);
 const EGLint xa[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE},pa[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
 EGLContext ctx=eglCreateContext(dpy,cfg,EGL_NO_CONTEXT,xa);EGLSurface surf=eglCreatePbufferSurface(dpy,cfg,pa);eglMakeCurrent(dpy,surf,surf,ctx);

 XrGraphicsBindingOpenGLESAndroidKHR gb{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};gb.display=dpy;gb.config=cfg;gb.context=ctx;
 XrSessionCreateInfo si{XR_TYPE_SESSION_CREATE_INFO};si.next=&gb;si.systemId=sys;XrSession ses;CHECK(xrCreateSession(inst,&si,&ses));
 XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};rs.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;rs.poseInReferenceSpace.orientation.w=1;
 XrSpace local;CHECK(xrCreateReferenceSpace(ses,&rs,&local));

 XrActionSetCreateInfo as{XR_TYPE_ACTION_SET_CREATE_INFO};strcpy(as.actionSetName,"play");strcpy(as.localizedActionSetName,"Play");
 XrActionSet set;CHECK(xrCreateActionSet(inst,&as,&set));
 XrPath hp[2],gp[2],prof;xrStringToPath(inst,"/user/hand/left",&hp[0]);xrStringToPath(inst,"/user/hand/right",&hp[1]);
 xrStringToPath(inst,"/user/hand/left/input/grip/pose",&gp[0]);xrStringToPath(inst,"/user/hand/right/input/grip/pose",&gp[1]);
 XrActionCreateInfo ac{XR_TYPE_ACTION_CREATE_INFO};strcpy(ac.actionName,"hand");strcpy(ac.localizedActionName,"Hand");ac.actionType=XR_ACTION_TYPE_POSE_INPUT;ac.countSubactionPaths=2;ac.subactionPaths=hp;
 XrAction act;CHECK(xrCreateAction(set,&ac,&act));
 XrActionSuggestedBinding sb[2]={{act,gp[0]},{act,gp[1]}};
 xrStringToPath(inst,"/interaction_profiles/oculus/touch_controller",&prof);
 XrInteractionProfileSuggestedBinding ps{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};ps.interactionProfile=prof;ps.countSuggestedBindings=2;ps.suggestedBindings=sb;
 CHECK(xrSuggestInteractionProfileBindings(inst,&ps));
 XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};at.countActionSets=1;at.actionSets=&set;CHECK(xrAttachSessionActionSets(ses,&at));
 XrSpace hs[2];for(int i=0;i<2;i++){XrActionSpaceCreateInfo s{XR_TYPE_ACTION_SPACE_CREATE_INFO};s.action=act;s.subactionPath=hp[i];s.poseInActionSpace.orientation.w=1;CHECK(xrCreateActionSpace(ses,&s,&hs[i]));}

 XrViewConfigurationView vc[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};uint32_t nv;
 CHECK(xrEnumerateViewConfigurationViews(inst,sys,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,2,&nv,vc));
 uint32_t formatCount=0;CHECK(xrEnumerateSwapchainFormats(ses,0,&formatCount,nullptr));
 std::vector<int64_t> formats(formatCount);CHECK(xrEnumerateSwapchainFormats(ses,formatCount,&formatCount,formats.data()));
 int64_t swapchainFormat=0;
 for(int64_t f:formats)if(f==GL_SRGB8_ALPHA8){swapchainFormat=f;break;}
 if(!swapchainFormat)for(int64_t f:formats)if(f==GL_RGBA8){swapchainFormat=f;break;}
 if(!swapchainFormat){__android_log_print(ANDROID_LOG_ERROR,"manor","No supported RGBA OpenGL ES swapchain format");abort();}
 Eye eye[2];
 for(int i=0;i<2;i++){Eye&e=eye[i];e.w=vc[i].recommendedImageRectWidth;e.h=vc[i].recommendedImageRectHeight;
  XrSwapchainCreateInfo c{XR_TYPE_SWAPCHAIN_CREATE_INFO};c.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;c.format=swapchainFormat;c.sampleCount=c.faceCount=c.arraySize=c.mipCount=1;c.width=e.w;c.height=e.h;
  CHECK(xrCreateSwapchain(ses,&c,&e.sc));uint32_t n;CHECK(xrEnumerateSwapchainImages(e.sc,0,&n,nullptr));e.img.assign(n,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
  CHECK(xrEnumerateSwapchainImages(e.sc,n,&n,(XrSwapchainImageBaseHeader*)e.img.data()));
  glGenRenderbuffers(1,&e.depth);glBindRenderbuffer(GL_RENDERBUFFER,e.depth);glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,e.w,e.h);}
 GLuint fbo,prog=glCreateProgram();glGenFramebuffers(1,&fbo);
 for(int i=0;i<2;i++){GLuint s=glCreateShader(i?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER);glShaderSource(s,1,i?&FS:&VS,nullptr);glCompileShader(s);glAttachShader(prog,s);}
 glLinkProgram(prog);GLint um=glGetUniformLocation(prog,"mvp"),uf=glGetUniformLocation(prog,"fog"),ufl=glGetUniformLocation(prog,"flash");

 // assets
 AAsset*asset=AAssetManager_open(app->activity->assetManager,"scene.z",AASSET_MODE_BUFFER);if(!asset)abort();
 const unsigned char*z=(const unsigned char*)AAsset_getBuffer(asset);uint32_t rawSize;memcpy(&rawSize,z,4);
 std::vector<unsigned char> raw(rawSize);uLongf got=rawSize;
 if(uncompress(raw.data(),&got,z+4,AAsset_getLength(asset)-4)!=Z_OK)abort();
 const char*p=(const char*)raw.data();
 auto rd=[&](void*d,size_t n){memcpy(d,p,n);p+=n;};
 int nt;rd(&nt,4);std::vector<GLuint> tex(nt);glGenTextures(nt,tex.data());
 for(int i=0;i<nt;i++){int w,h;rd(&w,4);rd(&h,4);glBindTexture(GL_TEXTURE_2D,tex[i]);
  glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,p);p+=(size_t)w*h*4;
  glGenerateMipmap(GL_TEXTURE_2D);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_MIRRORED_REPEAT);}
 int nm;rd(&nm,4);std::vector<Mesh> ms(nm);
 for(auto&m:ms){rd(&m.tex,4);rd(&m.group,4);rd(&m.n,4);rd(m.p,40);m.data=p;m.vao=0;p+=(size_t)m.n*32;}
 int uploaded=0;
 auto upload=[&](Mesh&m){GLuint b;glGenVertexArrays(1,&m.vao);glBindVertexArray(m.vao);glGenBuffers(1,&b);glBindBuffer(GL_ARRAY_BUFFER,b);
  glBufferData(GL_ARRAY_BUFFER,(size_t)m.n*32,m.data,GL_STATIC_DRAW);
  const int size[3]={3,2,3},off[3]={0,12,20};for(int a=0;a<3;a++){glEnableVertexAttribArray(a);glVertexAttribPointer(a,size[a],GL_FLOAT,GL_FALSE,32,(void*)(intptr_t)off[a]);}uploaded++;};
 auto isIntro=[](int g){return g==0||g==2||g==3;};
 for(auto&m:ms)if(isIntro(m.group)||m.group==5)upload(m);

 manor_audio::AudioEngine audio;
 audio.start();
 audio.trigger(manor_audio::Effect::Start);
 bool playing=false,handOk[2]={},had[2]={};float t=0,prg=0,flash=0,rig[3]={0,.1f,25},vel[3]={},prev[2][3]={},hand[2][3]={};XrTime last=0;
 float ambientCue=0,footstepDistance=0,touchCooldown=0;
 while(!app->destroyRequested){
  int ev;android_poll_source*src;
  while(ALooper_pollOnce(running?0:50,nullptr,&ev,(void**)&src)>=0){if(src)src->process(app,src);if(app->destroyRequested)break;}
  XrEventDataBuffer e{XR_TYPE_EVENT_DATA_BUFFER};
  while(xrPollEvent(inst,&e)==XR_SUCCESS){
   if(e.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){auto st=((XrEventDataSessionStateChanged*)&e)->state;
    if(st==XR_SESSION_STATE_READY){XrSessionBeginInfo b{XR_TYPE_SESSION_BEGIN_INFO};b.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;CHECK(xrBeginSession(ses,&b));running=true;}
    if(st==XR_SESSION_STATE_STOPPING){CHECK(xrEndSession(ses));running=false;}
    if((st==XR_SESSION_STATE_EXITING||st==XR_SESSION_STATE_LOSS_PENDING)&&!quit){quit=true;ANativeActivity_finish(app->activity);}}
   e={XR_TYPE_EVENT_DATA_BUFFER};}
  if(!running||app->destroyRequested)continue;
  XrFrameState fs{XR_TYPE_FRAME_STATE};CHECK(xrWaitFrame(ses,nullptr,&fs));CHECK(xrBeginFrame(ses,nullptr));
  XrCompositionLayerProjectionView pv[2]={{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
  bool drawn=false;
  if(fs.shouldRender){
   float dt=last?std::min((fs.predictedDisplayTime-last)*1e-9f,.05f):.013f;last=fs.predictedDisplayTime;if(dt<=0)dt=.001f;t+=dt;
   XrActiveActionSet aa{set,XR_NULL_PATH};XrActionsSyncInfo sy{XR_TYPE_ACTIONS_SYNC_INFO};sy.countActiveActionSets=1;sy.activeActionSets=&aa;xrSyncActions(ses,&sy);
   for(int i=0;i<2;i++){XrSpaceLocation l{XR_TYPE_SPACE_LOCATION};handOk[i]=XR_SUCCEEDED(xrLocateSpace(hs[i],local,fs.predictedDisplayTime,&l))&&(l.locationFlags&XR_SPACE_LOCATION_POSITION_VALID_BIT);
    if(handOk[i]){hand[i][0]=l.pose.position.x;hand[i][1]=l.pose.position.y;hand[i][2]=l.pose.position.z;}}
   if(!playing){
    for(auto&m:ms)if(!m.vao){upload(m);break;}
    float want=std::min((float)uploaded/nm,t/6);prg=std::min(want,prg+dt/3);
     if(prg>=1){playing=true;flash=1;audio.setPlaying(true);audio.setIntensity(.55f);
      audio.trigger(manor_audio::Effect::Reveal);audio.trigger(manor_audio::Effect::Whoosh,.2f,.8f);
      audio.trigger(manor_audio::Effect::Sparkle,-.7f,.7f);audio.trigger(manor_audio::Effect::Sparkle,.7f,.7f);}
   }else{
    flash=std::max(0.f,flash-dt/1.2f);
    float push[3]={};for(int i=0;i<2;i++){if(handOk[i]&&had[i]){push[0]+=prev[i][0]-hand[i][0];push[2]+=prev[i][2]-hand[i][2];}had[i]=handOk[i];memcpy(prev[i],hand[i],12);}
    for(int k=0;k<3;k+=2)vel[k]+=push[k]*2.8f/dt;
    float s=hypotf(vel[0],vel[2]);
    if(s>0){float c=std::min(s,5.f),next=std::max(0.f,c-4.5f*dt);for(int k=0;k<3;k+=2){rig[k]+=vel[k]/s*c*dt;vel[k]*=next/s;}
     footstepDistance+=c*dt;if(footstepDistance>1.15f){footstepDistance=0;audio.trigger(manor_audio::Effect::Footfall,((int)(t*10)%2)?-.35f:.35f,.75f);}}
    touchCooldown=std::max(0.f,touchCooldown-dt);
    for(int i=0;i<2;i++){
     if(handOk[i]&&had[i]&&touchCooldown<=0){
      float dx=hand[i][0]-prev[i][0],dy=hand[i][1]-prev[i][1],dz=hand[i][2]-prev[i][2];
      float motion=sqrtf(dx*dx+dy*dy+dz*dz);
      if(motion>.018f){audio.trigger(manor_audio::Effect::Touch,hand[i][0]>.0f?.65f:-.65f,.42f);touchCooldown=.12f;}
     }
    }
    ambientCue+=dt;
    if(ambientCue>4.5f){ambientCue=0;
     int cue=(int)(t/4.5f)%4;
     if(cue==0)audio.trigger(manor_audio::Effect::AmbientPulse,-.4f,.3f);
     else if(cue==1)audio.trigger(manor_audio::Effect::Heartbeat,.25f,.28f);
     else if(cue==2)audio.trigger(manor_audio::Effect::Glitch,.8f,.22f);
     else audio.trigger(manor_audio::Effect::Sparkle,-.8f,.32f);}
   }
   float base[3]={playing?rig[0]:0,(playing?rig[1]:0)+1.65f,playing?rig[2]:0};
   XrViewLocateInfo vl{XR_TYPE_VIEW_LOCATE_INFO};vl.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;vl.displayTime=fs.predictedDisplayTime;vl.space=local;
   XrViewState vs{XR_TYPE_VIEW_STATE};XrView views[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};CHECK(xrLocateViews(ses,&vl,&vs,2,&nv,views));
   if(vs.viewStateFlags&XR_VIEW_STATE_ORIENTATION_VALID_BIT){drawn=true;
    for(int i=0;i<2;i++){Eye&ey=eye[i];uint32_t idx;CHECK(xrAcquireSwapchainImage(ey.sc,nullptr,&idx));
     XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wi.timeout=XR_INFINITE_DURATION;CHECK(xrWaitSwapchainImage(ey.sc,&wi));
     glBindFramebuffer(GL_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,ey.img[idx].image,0);
     glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,ey.depth);
     glViewport(0,0,ey.w,ey.h);glEnable(GL_DEPTH_TEST);
     float wht=flash;glClearColor(.041f+wht,.018f+wht,.058f+wht,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
     glUseProgram(prog);glUniform1f(uf,playing?.012f:0);glUniform1f(ufl,flash);
     XrVector3f ep=views[i].pose.position;M vp=proj(views[i].fov)*view(views[i].pose.orientation,base[0]+ep.x,base[1]+ep.y,base[2]+ep.z);
     for(auto&m:ms){
      if(!m.vao||(m.group!=5&&isIntro(m.group)==playing))continue;
      glBindTexture(GL_TEXTURE_2D,tex[m.tex]);glBindVertexArray(m.vao);
      auto draw=[&](const M&model){M mvp=vp*model;glUniformMatrix4fv(um,1,GL_FALSE,mvp.m);glDrawArrays(GL_TRIANGLES,0,m.n);};
      if(m.group==2){float k=std::min(1.f,std::max(0.f,(prg-m.p[9])/.65f));k=k*k*(3-2*k);float q=1-k;
       draw(tr(m.p[3]+(m.p[0]-m.p[3])*k,m.p[4]+(m.p[1]-m.p[4])*k+sinf(t*3+m.p[9]*20)*.04f*q,m.p[5]+(m.p[2]-m.p[5])*k)*rot(0,m.p[6]*q)*rot(1,m.p[7]*q)*rot(2,m.p[8]*q));}
      else if(m.group==3){M s=ident();s.m[0]=std::max(prg,.001f);draw(tr(-.6f,.86f,-1.995f)*s);}
      else if(m.group==4)draw(tr(rig[0],rig[1],rig[2]));
      else if(m.group==5){for(int h=0;h<2;h++)if(handOk[h])draw(tr(base[0]+hand[h][0],base[1]+hand[h][1],base[2]+hand[h][2]));}
      else if(m.group==6)draw(tr(0,sinf(t*.2f)*.4f,0));
      else draw(ident());
     }
     CHECK(xrReleaseSwapchainImage(ey.sc,nullptr));
     pv[i].pose=views[i].pose;pv[i].fov=views[i].fov;pv[i].subImage.swapchain=ey.sc;pv[i].subImage.imageRect.extent={ey.w,ey.h};
    }
   }
  }
  XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};layer.space=local;layer.viewCount=2;layer.views=pv;
  const XrCompositionLayerBaseHeader*layers[]={(XrCompositionLayerBaseHeader*)&layer};
  XrFrameEndInfo fe{XR_TYPE_FRAME_END_INFO};fe.displayTime=fs.predictedDisplayTime;fe.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;fe.layerCount=drawn?1:0;fe.layers=layers;
  CHECK(xrEndFrame(ses,&fe));
 }
 AAsset_close(asset);xrDestroySession(ses);xrDestroyInstance(inst);eglDestroyContext(dpy,ctx);eglDestroySurface(dpy,surf);
 running=quit=false;app->activity->vm->DetachCurrentThread();
}
