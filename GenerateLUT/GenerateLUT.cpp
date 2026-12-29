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
 * OFX GenerateLUT plugin: write the 3D LUT of the colour corrections applied to a CMSTestPattern.
 */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#include "ofxsFileOpen.h"
#include "ofxsThreadSuite.h"

#include "../CMSTestPattern/CMSTestPattern.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "GenerateLUTOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Write a 3D LUT file of the colour corrections between a CMSTestPattern and this node.\n\n" \
    "Connect a CMSTestPattern, then the colour corrections that the LUT should hold, then GenerateLUT, set " \
    "the Output File, and press Generate: GenerateLUT reads the colour of each patch of the pattern at the " \
    "current frame and writes them as a 3D LUT of the pattern's cube size, whose input values span 0 to 1. " \
    "The image passes through unchanged.\n\n" \
    "The cube size is found from the size of the input image, so the pattern must not be transformed or " \
    "cropped on its way, and the corrections must treat each pixel on its own (no blur, no transform). " \
    "Proxy rendering must be off, so that the patches are read at full resolution.\n\n" \
    "The formats are the cineSpace .csp and the .cube format (Iridas/Adobe Cube LUT), which OCIO (and so " \
    "OCIOFileTransform) reads up to a cube size of 129: GenerateLUT refuses larger patterns. Generate " \
    "is refused on the hosts that don't give the input's image to a button press."
#define kPluginIdentifier "net.sf.openfx.GenerateLUT"
// History:
// version 1.0: initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamFile "file"
#define kParamFileLabel "Output File"
#define kParamFileHint "The LUT file that Generate writes (it is replaced if it exists)."

#define kParamFileType "fileType"
#define kParamFileTypeLabel "File Type"
#define kParamFileTypeHint "The format of the LUT file: auto chooses it from the extension of the Output File."
#define kParamFileTypeOptionAuto "auto", "The format of the extension of the Output File (.csp or .cube).", "auto"
#define kParamFileTypeOptionCsp "csp", "A cineSpace 3D LUT (.csp), with an identity pre-LUT.", "csp"
#define kParamFileTypeOptionCube "cube", "A 3D LUT in the .cube format (Iridas/Adobe Cube LUT).", "cube"

enum FileTypeEnum
{
    eFileTypeAuto = 0,
    eFileTypeCsp,
    eFileTypeCube,
};

// The largest 3D LUT that OCIO reads (Max3DLUTLength in its LutLimits.h), in both formats.
constexpr int kMaxLUTSize = 129;

#define kParamGenerate "generate"
#define kParamGenerateLabel "Generate"
#define kParamGenerateHint "Read the patches of the input at the current frame and write the LUT to the Output File."

// The lower-case extension of path ("" if none).
std::string
extensionOf(const std::string& path)
{
    const std::size_t slash = path.find_last_of("/\\");
    const std::size_t dot = path.find_last_of('.');
    if ( (dot == std::string::npos) || ( (slash != std::string::npos) && (dot < slash) ) ) {
        return std::string();
    }
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) {
        if ( (c >= 'A') && (c <= 'Z') ) {
            c = (char)(c - 'A' + 'a');
        }
    }

    return ext;
}

// Writes to f the LUT of cube size n, whose 3 n^3 values (red fastest) are rgb, one block of lines at a
// time; false if writing fails.
bool
writeLut(std::FILE* f,
         FileTypeEnum type,
         int n,
         const std::vector<float>& rgb)
{
    std::ostringstream os;

    os.imbue( std::locale::classic() );
    os.precision(9); // enough for a float to read back exactly
    if (type == eFileTypeCsp) {
        // the three pre-LUTs are identities over [0, 1]
        os << "CSPLUTV100\n3D\n\n";
        for (int c = 0; c < 3; ++c) {
            os << "2\n0 1\n0 1\n";
        }
        os << '\n' << n << ' ' << n << ' ' << n << '\n';
    } else {
        os << "LUT_3D_SIZE " << n << '\n';
        os << "DOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n";
    }
    const std::size_t block = 3 * (std::size_t)n * n; // the lines of one blue value
    for (std::size_t i = 0; i + 2 < rgb.size(); i += 3) {
        os << rgb[i] << ' ' << rgb[i + 1] << ' ' << rgb[i + 2] << '\n';
        if ( ( (i + 3) % block == 0 ) || (i + 3 >= rgb.size() ) ) {
            const std::string text = os.str();
            if (std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
                return false;
            }
            os.str( std::string() );
        }
    }

    return true;
}

// The colour of the pixel of img at (x, y), normalized to [0, 1]; false if the pixel is outside.
template <class PIX, int maxValue>
bool
pixelRGB(const Image& img,
         int x,
         int y,
         float rgb[3])
{
    const PIX* pix = (const PIX*)img.getPixelAddress(x, y);
    if (!pix) {
        return false;
    }
    for (int c = 0; c < 3; ++c) {
        rgb[c] = pix[c] / (float)maxValue;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class GenerateLUTPlugin
    : public ImageEffect
{
public:
    GenerateLUTPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _file(NULL)
        , _fileType(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
        _file = fetchStringParam(kParamFile);
        _fileType = fetchChoiceParam(kParamFileType);
        assert(_dstClip && _srcClip && _file && _fileType);
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    virtual bool isIdentity(const IsIdentityArguments & /*args*/, Clip * &identityClip, double & /*identityTime*/, int& /*view*/, std::string& /*plane*/) OVERRIDE FINAL
    {
        identityClip = _srcClip;

        return true;
    }

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    // writes the LUT of the input at time; the error message if it fails, else an empty string
    std::string generate(double time, const OfxPointD& renderScale);

private:
    Clip *_dstClip;
    Clip *_srcClip;
    StringParam* _file;
    ChoiceParam* _fileType;
};

void
GenerateLUTPlugin::render(const RenderArguments &args)
{
    // an identity (isIdentity()), but a host may render it anyway: copy the input
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    auto_ptr<const Image> src( _srcClip->isConnected() ? _srcClip->fetchImage(args.time) : 0 );
    if ( src.get() && ( (src->getPixelDepth() != dst->getPixelDepth() ) ||
                        (src->getPixelComponents() != dst->getPixelComponents() ) ) ) {
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }
    copyPixels( *this, args.renderWindow, args.renderScale, src.get(), dst.get() );
}

std::string
GenerateLUTPlugin::generate(double time,
                            const OfxPointD& renderScale)
{
    std::string path;
    _file->getValue(path);
    if ( path.empty() ) {
        return "no Output File.";
    }
    FileTypeEnum type = (FileTypeEnum)_fileType->getValue();
    if (type == eFileTypeAuto) {
        const std::string ext = extensionOf(path);
        if (ext == "csp") {
            type = eFileTypeCsp;
        } else if (ext == "cube") {
            type = eFileTypeCube;
        } else {
            return "the extension of the Output File is not .csp or .cube: choose a File Type.";
        }
    }
    if ( !_srcClip->isConnected() ) {
        return "no input connected.";
    }
    if ( (renderScale.x != 1.) || (renderScale.y != 1.) ) {
        return "the patches can only be read at full resolution: turn proxy rendering off.";
    }
    if (getImageEffectHostDescription()->hostName.compare(0, 14, "DaVinciResolve") == 0) {
        // the images fetched from a button press have the right bounds but garbage content there
        // (README-hosts.txt): a LUT made from them would be wrong without a word
        return "this host does not give the input's image to a button press, so the LUT can't be read.";
    }
    // The Region of Definition is fetched one row of pixels at a time, through the centres of a row of
    // patches: outside a render there is no Region of Interest, which is what clipGetImage fetches without
    // a region (OFX spec), and the whole pattern would take gigabytes.
    const OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    const double par = _srcClip->getPixelAspectRatio();
    OfxRectI window;
    Coords::toPixelNearest(rod, renderScale, par, &window);
    const int n = CMSTestPattern::cubeSizeOf( (long long)window.x2 - window.x1, (long long)window.y2 - window.y1 );
    if (n < 2) {
        return "the input is not the image of a CMSTestPattern of cube size 2 or more (its size does not match one).";
    }
    if (n > kMaxLUTSize) {
        return "the cube size of the pattern is larger than 129, the largest 3D LUT that OCIO reads: use a "
               "smaller RGB 3D LUT Cube Size.";
    }
    const long long columns = CMSTestPattern::layout(n).columns;
    const long long entries = (long long)n * n * n;
    std::vector<float> rgb( (std::size_t)(3 * entries) );
    for (long long row = 0; row * columns < entries; ++row) {
        // the row of pixels through the centres of this row of patches
        const int y = window.y1 + (int)(row * CMSTestPattern::kPatch + CMSTestPattern::kPatch / 2);
        const OfxRectD strip = {rod.x1, (double)y, rod.x2, (double)(y + 1)};
        auto_ptr<const Image> src( _srcClip->fetchImage(time, strip) );
        if ( !src.get() ) {
            return "the input image could not be fetched.";
        }
        if (src->getPixelComponentCount() < 3) {
            return "the input has no RGB channels.";
        }
        for (long long i = row * columns; i < (std::min)( (row + 1) * columns, entries ); ++i) {
            // the centre of each patch
            const int x = window.x1 + (int)( (i % columns) * CMSTestPattern::kPatch + CMSTestPattern::kPatch / 2 );
            float* v = &rgb[(std::size_t)(3 * i)];
            bool ok = false;
            switch ( src->getPixelDepth() ) {
            case eBitDepthUByte:
                ok = pixelRGB<unsigned char, 255>(*src, x, y, v);
                break;
            case eBitDepthUShort:
                ok = pixelRGB<unsigned short, 65535>(*src, x, y, v);
                break;
            case eBitDepthFloat:
                ok = pixelRGB<float, 1>(*src, x, y, v);
                break;
            default:
                break;
            }
            if (!ok) {
                return "the input image does not cover the pattern.";
            }
            if ( !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) ) {
                return "the colour corrections give NaN or infinite values, which a LUT file can't hold.";
            }
        }
    }
    std::FILE* f = OFX::fopen_utf8(path.c_str(), "wb"); // "\n" line ends on every platform
    if (!f) {
        return "cannot write the Output File " + path + ".";
    }
    const bool written = writeLut(f, type, n, rgb);
    if ( (std::fclose(f) != 0) || !written ) {
        OFX::remove_utf8( path.c_str() ); // no partial LUT file
        return "cannot write the Output File " + path + ".";
    }

    return std::string();
}

void
GenerateLUTPlugin::changedParam(const InstanceChangedArgs &args,
                                const std::string &paramName)
{
    if ( (paramName != kParamGenerate) || (args.reason != eChangeUserEdit) ) {
        return;
    }
    const std::string error = generate(args.time, args.renderScale);
    if ( !error.empty() ) {
        sendMessage(Message::eMessageError, "", "Generate: " + error);
    }
}

mDeclarePluginFactory(GenerateLUTPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
GenerateLUTPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
GenerateLUTPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                            ContextEnum /*context*/)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamFile);
        param->setLabel(kParamFileLabel);
        param->setHint(kParamFileHint);
        param->setStringType(eStringTypeFilePath);
        param->setFilePathExists(false); // a file to write
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFileType);
        param->setLabel(kParamFileTypeLabel);
        param->setHint(kParamFileTypeHint);
        assert(param->getNOptions() == eFileTypeAuto);
        param->appendOption(kParamFileTypeOptionAuto);
        assert(param->getNOptions() == eFileTypeCsp);
        param->appendOption(kParamFileTypeOptionCsp);
        assert(param->getNOptions() == eFileTypeCube);
        param->appendOption(kParamFileTypeOptionCube);
        param->setDefault( (int)eFileTypeAuto );
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamGenerate);
        param->setLabel(kParamGenerateLabel);
        param->setHint(kParamGenerateHint);
        if (page) {
            page->addChild(*param);
        }
    }
}

ImageEffect*
GenerateLUTPluginFactory::createInstance(OfxImageEffectHandle handle,
                                         ContextEnum /*context*/)
{
    return new GenerateLUTPlugin(handle);
}

static GenerateLUTPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
