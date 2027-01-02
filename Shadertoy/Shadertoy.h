/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX Shadertoy plugin.
 */

#ifndef Misc_Shadertoy_h
#define Misc_Shadertoy_h

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include <climits>
#include <cfloat> // DBL_MAX

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include <mutex>
#include <chrono>

#include "ShadertoyRenderQueue.h"

namespace OFX {
class OGLContext; // ofxsOGLRender.h
}

#define SHADERTOY_NBINPUTS 4 // number of input channels (the standard shadertoy has 4 inputs)
#define SHADERTOY_NBBUFFERS 4 // Buffer A to Buffer D
#define SHADERTOY_NBTABS (SHADERTOY_NBBUFFERS + 1) // the tabs that are rendered: the buffers, then Image
#define SHADERTOY_NBUNIFORMS 20 // number of additional uniforms (if more than 7, Nuke 7's parameter page goes blank when unfolding the Extra Parameters group)
#define SHADERTOY_NBUNIFORMS_NUKE7 7

namespace Shadertoy {

void getShadertoyPluginID(OFX::PluginFactoryArray &ids);

struct ShadertoyShaderOpenGL;

// The tabs of a shader: those that are rendered, in their order, and the code that they have in common
enum TabEnum
{
    eTabBufferA = 0, // to Buffer D
    eTabImage = SHADERTOY_NBBUFFERS,
    eTabCommon,
};

// The sources of the tabs, by TabEnum
typedef std::array<std::string, SHADERTOY_NBTABS + 1> ShaderSources;

// The tabs that a frame needs. They are rendered in the order of TabEnum: a tab reads the image of this frame of a buffer
// before it, and the previous image of itself or of a buffer after it.
struct TabGraph
{
    bool used[SHADERTOY_NBTABS] = {}; // Image, and the buffers that it reads, directly or not
    int lastReader[SHADERTOY_NBBUFFERS] = {}; // the last tab that reads the image of this frame
    bool readsPrevious[SHADERTOY_NBBUFFERS] = {}; // does a tab read the image of the previous frame?
    bool hasFeedback = false; // for any buffer
};

/** @brief The plugin that does our work */
class ShadertoyPlugin
    : public OFX::ImageEffect
{
#if defined(HAVE_OSMESA)
    struct OSMesaPrivate;
#endif

public:
#if defined(HAVE_OSMESA)
    enum CPUDriverEnum
    {
        eCPUDriverSoftPipe = 0,
        eCPUDriverLLVMPipe,
        eCPUDriverSWR,
    };

#endif

    enum ShaderLanguageEnum
    {
        eShaderLanguageWebGL1 = 0, // GLSL ES 1.00, compiled as GLSL 1.20
        eShaderLanguageWebGL2, // GLSL ES 3.00, compiled as GLSL 3.30
    };

    enum UniformTypeEnum
    {
        eUniformTypeNone,
        eUniformTypeBool,
        eUniformTypeInt,
        eUniformTypeFloat,
        eUniformTypeVec2,
        eUniformTypeVec3,
        eUniformTypeVec4,
    };

    enum FilterEnum
    {
        eFilterNearest = 0,
        eFilterLinear,
        eFilterMipmap,
        eFilterAnisotropic
    };

    enum WrapEnum
    {
        eWrapRepeat = 0,
        eWrapClamp,
        eWrapMirror
    };

    // What a tab reads in its iChannel0..3
    struct TabChannel
    {
        int input = 0; // an input of the node (0 to SHADERTOY_NBINPUTS - 1), or SHADERTOY_NBINPUTS + a buffer
        FilterEnum filter = eFilterMipmap;
        WrapEnum wrap = eWrapRepeat;
        std::string label; // of the input of the node
        std::string hint;
    };

    enum BBoxEnum
    {
        eBBoxDefault,
        eBBoxFormat,
        //eBBoxSize,
        eBBoxUnion,
        eBBoxIntersection,
        eBBoxIChannel
    };

    // a simple variant to represent an extra parameter
    class ExtraParameter
    {
public:
        union ExtraParameterValue
        {
            bool b; // bool
            int i; // int
            double f[4]; // float, vec2, vec3, vec4
        };

        struct less_than_pos
        {
            inline bool operator() (const ExtraParameter& struct1, const ExtraParameter& struct2)
            {
                return (struct1._pos < struct2._pos);
            }
        };
private:
        UniformTypeEnum _type;
        std::string _name;
        std::string _label;
        std::string _hint;
        ExtraParameterValue _default;
        ExtraParameterValue _min;
        ExtraParameterValue _max;
        //ExtraParameterValue _displayMin;
        //ExtraParameterValue _displayMax;
        int _pos;

public:
        ExtraParameter()
            : _type(eUniformTypeNone)
            , _pos(-1)
        {
        }

        void init(UniformTypeEnum type,
                  const std::string& name)
        {
            _type = type;
            _name = name;
            _label = name;
            _hint.clear();
            switch (type) {
            case eUniformTypeNone:
                break;
            case eUniformTypeBool:
                _default.b = false;
                break;
            case eUniformTypeInt:
                _default.i = 0;
                _min.i = INT_MIN;
                _max.i = INT_MAX;
                //_displayMin.i = INT_MIN;
                //_displayMax.i = INT_MAX;
                break;
            case eUniformTypeVec4:
                _default.f[3] = 0;
                _min.f[3] = -DBL_MAX;
                _max.f[3] = DBL_MAX;
                //_displayMin.f[3] = -DBL_MAX;
                //_displayMax.f[3] = DBL_MAX;
                [[fallthrough]];
            case eUniformTypeVec3:
                _default.f[2] = 0;
                _min.f[2] = -DBL_MAX;
                _max.f[2] = DBL_MAX;
                //_displayMin.f[2] = -DBL_MAX;
                //_displayMax.f[2] = DBL_MAX;
                [[fallthrough]];
            case eUniformTypeVec2:
                _default.f[1] = 0;
                _min.f[1] = -DBL_MAX;
                _max.f[1] = DBL_MAX;
                //_displayMin.f[1] = -DBL_MAX;
                //_displayMax.f[1] = DBL_MAX;
                [[fallthrough]];
            case eUniformTypeFloat:
                _default.f[0] = 0;
                _min.f[0] = -DBL_MAX;
                _max.f[0] = DBL_MAX;
                //_displayMin.f[0] = -DBL_MAX;
                //_displayMax.f[0] = DBL_MAX;
                break;
            }
            _pos = -1;
        }

        UniformTypeEnum getType() const
        {
            return _type;
        }

        const std::string& getName() const
        {
            return _name;
        }

        const std::string& getLabel() const
        {
            return _label;
        }

        const std::string& getHint() const
        {
            return _hint;
        }

        ExtraParameterValue& getDefault()
        {
            return _default;
        }

        const ExtraParameterValue& getDefault() const
        {
            return _default;
        }

        ExtraParameterValue& getMin()
        {
            return _min;
        }

        const ExtraParameterValue& getMin() const
        {
            return _min;
        }

        ExtraParameterValue& getMax()
        {
            return _max;
        }

        const ExtraParameterValue& getMax() const
        {
            return _max;
        }

        int getPos()
        {
            return _pos;
        }

        void setPos(int pos)
        {
            _pos = pos;
        }

        void setLabel(const std::string& label)
        {
            _label = label;
        }

        void setHint(const std::string& hint)
        {
            _hint = hint;
        }

        void set(ExtraParameterValue& val,
                 bool b)
        {
            assert(_type == eUniformTypeBool);
            val.b = b;
        }

        void set(ExtraParameterValue& val,
                 int i)
        {
            assert(_type == eUniformTypeInt);
            val.i = i;
        }

        void set(ExtraParameterValue& val,
                 float f)
        {
            assert(_type == eUniformTypeFloat);
            val.f[0] = ftod(f);
        }

        void set(ExtraParameterValue& val,
                 float x,
                 float y)
        {
            assert(_type == eUniformTypeVec2);
            val.f[0] = ftod(x);
            val.f[1] = ftod(y);
        }

        void set(ExtraParameterValue& val,
                 float r,
                 float g,
                 float b)
        {
            assert(_type == eUniformTypeVec3);
            val.f[0] = ftod(r);
            val.f[1] = ftod(g);
            val.f[2] = ftod(b);
        }

        void set(ExtraParameterValue& val,
                 float r,
                 float g,
                 float b,
                 float a)
        {
            assert(_type == eUniformTypeVec4);
            val.f[0] = ftod(r);
            val.f[1] = ftod(g);
            val.f[2] = ftod(b);
            val.f[3] = ftod(a);
        }
    };

    struct Preset
    {
        Preset(const std::string& d, const std::string& f)
        : description(d)
        , filename(f)
        {
        }

        std::string description;
        std::string filename;
    };

    // What the last compilation extracted from the shader, for updateExtra()
    struct ImageShaderParams
    {
        std::vector<ExtraParameter> extraParameters;
        bool hasMouse = false;
        std::vector<bool> inputEnabled = std::vector<bool>(SHADERTOY_NBINPUTS);
        std::vector<std::string> inputLabel = std::vector<std::string>(SHADERTOY_NBINPUTS);
        std::vector<std::string> inputHint = std::vector<std::string>(SHADERTOY_NBINPUTS);
        BBoxEnum bbox = eBBoxDefault;
    };

public:
    /** @brief ctor */
    ShadertoyPlugin(OfxImageEffectHandle handle);

    virtual ~ShadertoyPlugin();

#ifdef HAVE_OSMESA
    static bool OSMesaDriverSelectable();
    // the drivers of the CPU Driver menu, in its order: those that the linked OSMesa has
    static const std::vector<CPUDriverEnum>& cpuDriverOptions();
    // the driver of a CPU Driver menu index, a position in cpuDriverOptions(); an index past the
    // options (e.g. a saved swr, the last option of older builds) gives the default driver, llvmpipe
    // if it is an option, else the first option
    static CPUDriverEnum cpuDriverOfOption(int index);
    // the menu index of the default driver
    static int cpuDriverDefaultOption();
#endif

public:
    static const char* mapUniformTypeToStr(UniformTypeEnum e)
    {
        switch (e) {
        case eUniformTypeNone:

            return NULL;
        case eUniformTypeBool:

            return "bool";
        case eUniformTypeInt:

            return "int";
        case eUniformTypeFloat:

            return "float";
        case eUniformTypeVec2:

            return "vec2";
        case eUniformTypeVec3:

            return "vec3";
        case eUniformTypeVec4:

            return "vec4";
        }

        return NULL;
    };

private:
    /* Override the render */
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;

    /* The purpose of this action is to allow a plugin to set up any data it may need
       to do OpenGL rendering in an instance. */
    virtual void* contextAttached(bool createContextData) OVERRIDE FINAL;
    /* The purpose of this action is to allow a plugin to deallocate any resource
       allocated in \ref ::kOfxActionOpenGLContextAttached just before the host
       decouples a plugin from an OpenGL context. */
    virtual void contextDetached(void* contextData) OVERRIDE FINAL;

    /* The OpenGL context is also set when beginSequenceRender() and endSequenceRender()
       are called. This may be useful to allocate/deallocate sequence-specific OpenGL data. */
    virtual void beginSequenceRender(const OFX::BeginSequenceRenderArguments &args) OVERRIDE FINAL;
    virtual void endSequenceRender(const OFX::EndSequenceRenderArguments &args) OVERRIDE FINAL;

    void initOpenGL();
    void initMesa();
    void exitOpenGL();
    void exitMesa();
    void renderGL(const OFX::RenderArguments &args);
    // the context of a Shader Language in the current one, or null and the reason in error
    static std::unique_ptr<OFX::OGLContext> createOpenGLContext(ShaderLanguageEnum language, std::string& error);
    void renderMesa(const OFX::RenderArguments &args);

    // override the rod call
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const OFX::RegionsOfInterestArguments &args, OFX::RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual void getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void getFramesNeeded(const OFX::FramesNeededArguments &args, OFX::FramesNeededSetter &frames) OVERRIDE FINAL;
    virtual void purgeCaches() OVERRIDE FINAL;
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;
    virtual void changedParam(const OFX::InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL;

private:
    void updateVisibility();
    void updateVisibilityParam(unsigned i, bool visible);
    void updateExtra();
    void updateFeedback(const ShaderSources& sources);
    bool getFeedbackRange(double time, unsigned input, OfxRangeD& range) const;
    OfxRectD clipRegion(unsigned input, double time) const;
    void freeFeedback();
    void updateClips();
    void resetParamsValues();
    enum ShaderUpdateEnum
    {
        eShaderUpdateNew, // the source of another shader, from a file or a preset
        eShaderUpdateReload, // the file of the current shader, read again
        eShaderUpdateAutoParams, // the sources as they are
    };

    void updateChannels(ShaderUpdateEnum update);
    void enableInput(int input);
    void getSources(ShaderSources& sources) const;
    void setSources(const ShaderSources& sources);
    bool loadImageShader(const std::string& fileName, bool isPreset, ShaderUpdateEnum update);
    static double ftod(float f);

    // do not need to delete these, the ImageEffect is managing them for us
    OFX::Clip *_dstClip;
    std::vector<OFX::Clip*> _srcClips;
    std::vector<OFX::BooleanParam*> _inputEnable;
    std::vector<OFX::StringParam*> _inputLabel;
    std::vector<OFX::StringParam*> _inputHint;
    // the input, the filter and the wrap mode of iChannel0..3 in each tab
    typedef std::array<std::array<OFX::ChoiceParam*, SHADERTOY_NBINPUTS>, SHADERTOY_NBTABS> ChannelParams;
    ChannelParams _channelInput;
    ChannelParams _channelFilter;
    ChannelParams _channelWrap;
    OFX::ChoiceParam *_bbox;
    OFX::ChoiceParam *_format;
    OFX::Int2DParam *_formatSize;
    OFX::DoubleParam *_formatPar;
    OFX::StringParam *_imageShaderFileName;
    OFX::StringParam *_imageShaderPresetDir;
    OFX::ChoiceParam *_imageShaderPreset;
    OFX::StringParam *_imageShaderPresetString;
    OFX::ChoiceParam *_shaderLanguage;
    std::array<OFX::StringParam*, SHADERTOY_NBTABS + 1> _sources; // by TabEnum
    OFX::PushButtonParam *_imageShaderCompile;
    OFX::IntParam *_startFrame;
    OFX::IntParam *_maxReplay;
    OFX::PushButtonParam *_resetBuffers;
    OFX::IntParam *_imageShaderTriggerRender;
    OFX::BooleanParam *_imageShaderParamsUpdated;
    OFX::BooleanParam *_mouseParams;
    OFX::Double2DParam *_mousePosition;
    OFX::Double2DParam *_mouseClick;
    OFX::BooleanParam *_mousePressed;
    OFX::RGBAParam *_date;
    OFX::GroupParam *_groupExtra;
    OFX::IntParam *_paramCount;
    std::vector<OFX::GroupParam *> _paramGroup;
    std::vector<OFX::ChoiceParam *> _paramType;
    std::vector<OFX::StringParam *> _paramName;
    std::vector<OFX::StringParam *> _paramLabel;
    std::vector<OFX::StringParam *> _paramHint;
    std::vector<OFX::BooleanParam *> _paramValueBool;
    std::vector<OFX::IntParam *> _paramValueInt;
    std::vector<OFX::DoubleParam *> _paramValueFloat;
    std::vector<OFX::Double2DParam *> _paramValueVec2;
    std::vector<OFX::RGBParam *> _paramValueVec3;
    std::vector<OFX::RGBAParam *> _paramValueVec4;
    std::vector<OFX::BooleanParam *> _paramDefaultBool;
    std::vector<OFX::IntParam *> _paramDefaultInt;
    std::vector<OFX::DoubleParam *> _paramDefaultFloat;
    std::vector<OFX::Double2DParam *> _paramDefaultVec2;
    std::vector<OFX::RGBParam *> _paramDefaultVec3;
    std::vector<OFX::RGBAParam *> _paramDefaultVec4;
    std::vector<OFX::IntParam *> _paramMinInt;
    std::vector<OFX::DoubleParam *> _paramMinFloat;
    std::vector<OFX::Double2DParam *> _paramMinVec2;
    std::vector<OFX::IntParam *> _paramMaxInt;
    std::vector<OFX::DoubleParam *> _paramMaxFloat;
    std::vector<OFX::Double2DParam *> _paramMaxVec2;
    OFX::BooleanParam *_enableGPU;
    OFX::ChoiceParam *_cpuDriver;
    // _imageShaderMutex guards the five members below, which changedParam() and render() share, and the
    // imageShaderID and imageShaderUniformsID of the OpenGL context data (CP.50)
    std::mutex _imageShaderMutex;
    unsigned int _imageShaderID; // an ID that changes each time the shadertoy changes and needs to be recompiled
    unsigned int _imageShaderUniformsID; // an ID that changes each time the uniform names or count changed
    bool _imageShaderUpdateParams; // ask to extract parameters from the shader on next compilation
    ImageShaderParams _imageShaderParams; // what the compilation extracted, copied by updateExtra()
    bool _imageShaderCompiled;
    struct OpenGLContextData
    {
        OpenGLContextData()
            : maxAnisoMax(0.f)
            , imageShader(NULL)
            , imageShaderID(0)
            , imageShaderUniformsID(0)
        {
        }

        float maxAnisoMax; // 0 if there is no anisotropic filter
        void *imageShader; //shader information
        unsigned int imageShaderID; // the shader ID compiled for this context
        unsigned int imageShaderUniformsID; // the ID for custom uniform locations
    };

    OpenGLContextData _openGLContextData; // (OpenGL-only) - the single openGL context, in case the host does not support kNatronOfxImageEffectPropOpenGLContextData
    // Guards _openGLContextData and its programs (CP.2). "Any instance of a plugin can have multiple renders running
    // simultaneously" (eRenderFullySafe). An instance is attached to one OpenGL context at a time (ofxGPURender.h), but the
    // off-screen renders of DaVinci Resolve are CPU renders, which may run in several threads, each with its own context.
    std::timed_mutex _openGLContextDataMutex;
    std::mutex _rendererInfoMutex;
    std::string _rendererInfo;
    int _rendererInfoPath; // which render path filled _rendererInfo, see render()

    // Feedback: a buffer that reads the image of the previous frame.
    // What the sources and the params say, before a compilation: kFeedback, and 1 << i if a buffer reads the input i. Only
    // the compiled programs tell for sure (render()): until the user compiles an edited source, the host may be asked for
    // other frames and regions of the inputs than those that the old program reads.
    static constexpr unsigned int kFeedback = 1u << SHADERTOY_NBINPUTS;
    std::atomic<unsigned int> _feedback;
    std::atomic<unsigned int> _feedbackResets; // changes when the kept images must not be used any more
    std::atomic<unsigned int> _sequence; // changes at the beginning and at the end of each sequence render
    std::atomic<bool> _inSequence; // in a sequence render that isn't interactive
    std::atomic<bool> _renderFailed; // the persistent message is about a render, and the next good one clears it

    std::vector<Preset> _presets;
    
#if defined(HAVE_OSMESA)
    // A list of Mesa contexts available for rendering.
    // renderMesa() pops the last element, uses it, then pushes it back.
    // A new context is created if the list is empty.
    // That way, we can have multithreaded OSMesa rendering without having to create a context at each render
    std::list<OSMesaPrivate *> _osmesa;
    std::mutex _osmesaMutex;
    RenderQueue _feedbackQueue; // for the renders of a shader with feedback
#endif
};

void getChannelInfo(const char* fragmentShader, unsigned channel, std::string& label, std::string& hint, ShadertoyPlugin::FilterEnum& filter, ShadertoyPlugin::WrapEnum& wrap);

// "Buffer A" to "Buffer D", "Image", "Common"
const char* tabName(int tab);

// true if there is only white space in the source: a buffer then does not exist
bool isBlank(const std::string& source);

// Split a file whose tabs start with lines "// Tab: Common", "// Tab: Buffer A" to "// Tab: Buffer D", and "// Tab: Image".
// A file without these lines is an Image tab. The text before the first one goes to Common. Returns false, with a
// message in error, if there is another name.
bool splitTabs(const std::string& file, ShaderSources& sources, bool& hasTabs, std::string& error);

// Why a source that does not compile may be wrong, if it has the lines "// Tab:" of a file; else ""
std::string getTabsHint(const std::string& source);

// What the comment "// iChannelN: ..." of the tab, else of Common, says of a channel: an input ("Buffer A", or
// "iChannel1" for another input of the node) or the label of its own input, then a hint, a filter and a wrap mode. The
// name of a buffer without a source is a label. What the comment doesn't say is as in previous, else the default value.
ShadertoyPlugin::TabChannel getTabChannel(const ShaderSources& sources, int tab, unsigned channel, const ShadertoyPlugin::TabChannel* previous = nullptr);

// Does the code of the tab, or of Common, name this channel, or may a macro of it?
bool usesChannel(const ShaderSources& sources, int tab, unsigned channel);

// reads is the TabChannel::input of each channel of each tab, or -1 if the tab doesn't read it or if there is no such buffer
TabGraph getTabGraph(const int (&reads)[SHADERTOY_NBTABS][SHADERTOY_NBINPUTS]);

// In a compiler's log of this tab, replace the numbers of the source and of the line by "Buffer A, line 12" or "Common, line 3"
std::string nameLogTabs(const std::string& log, int tab);

void getBboxInfo(const char* fragmentShader, ShadertoyPlugin::BBoxEnum& bbox);

// The language that a "// Language: WebGL 2" comment of the source asks for. Returns false if there is none.
bool getLanguageInfo(const char* fragmentShader, ShadertoyPlugin::ShaderLanguageEnum& language);

// For a source that does not compile in this language: "X needs Shader Language WebGL 2" (or 1), where X is something
// of the source that only the other language has, if possible one that the compiler's log names; else an empty string.
std::string getLanguageHint(const std::string& source, const std::string& log, ShadertoyPlugin::ShaderLanguageEnum language);

void getExtraParameterInfo(const char* fragmentShader, ShadertoyPlugin::ExtraParameter &p);

} // namespace Shadertoy

#endif // Misc_Shadertoy_h
