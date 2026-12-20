"""Preserve WebKit blur pixels with exact averaging and a checked SSE2 path."""
from pathlib import Path
import sys

def optimize(text, header):
    anchor='#include "FEGaussianBlurSoftwareApplier.h"'
    if text.count(anchor)!=1:raise ValueError("Unexpected blur include")
    text=text.replace(anchor,anchor+'\n#include "'+str(header)+'"\n#include "'+str(header.with_name('BoxBlur.h'))+'"')
    alpha='    // Memory alignment is: RGBA, zero-index based.'
    rgba='    const int maxKernelSize = std::min(dxRight, effectWidth);'
    if text.count(alpha)!=1 or text.count(rgba)!=1:
        raise ValueError("Unexpected blur loops")
    text=text.replace(alpha,'    WyzarBlurAverage average(dx);\n'+alpha)
    text=text.replace(rgba,'''    if(!alphaImage && (edgeMode==EdgeModeType::None || edgeMode==EdgeModeType::Duplicate)
        && wyzarBoxBlur(srcPixelBuffer.bytes().data(),srcPixelBuffer.bytes().size(),
            dstPixelBuffer.bytes().data(),dstPixelBuffer.bytes().size(),dx,dxLeft,dxRight,
            stride,strideLine,effectWidth,effectHeight,edgeMode==EdgeModeType::Duplicate))
        return;
    WyzarBlurAverage average(dx);
'''+rgba)
    for channel,count in [('',1),('R',2),('G',2),('B',2),('A',2)]:
        before='sum'+channel+' / dx'
        if text.count(before)!=count:raise ValueError("Unexpected blur divisions")
        text=text.replace(before,'average(sum'+channel+')')
    text=text.replace(anchor,anchor+'\n#include "'+str(header.with_name('BlurMemo.h'))+'"\n#include <wtf/MainThread.h>\n'
        'static bool wyzarBlurMemoDisabled;\n'
        'extern "C" void wyzarSetBlurMemoDisabled(bool disabled){wyzarBlurMemoDisabled=disabled;}\n'
        'static WyzarBlurMemo& wyzarBlurMemo(){static WyzarBlurMemo memo;return memo;}\n'
        'extern "C" uint64_t wyzarBlurCacheStats(){auto& m=wyzarBlurMemo();return uint64_t(m.hits)<<32|m.misses;}\n')
    begin='    auto tempBuffer = destinationPixelBuffer->createScratchPixelBuffer(paintSize);'
    end='    applyPlatform(*destinationPixelBuffer, *tempBuffer, kernelSize.width(), kernelSize.height(), paintSize, result.isAlphaImage(), m_effect->edgeMode());\n    return true;'
    if text.count(begin)!=1 or text.count(end)!=1:raise ValueError("Unexpected blur apply")
    text=text.replace(begin,'    auto compute=[&]()->bool {\n'+begin)
    text=text.replace(end,end+'''\n    };
    if(wyzarBlurMemoDisabled || !WTF::isMainThread())return compute();
    auto bytes=destinationPixelBuffer->bytes();
    return wyzarBlurMemo().apply(bytes.data(),bytes.size(),
        {unsigned(paintSize.width()),unsigned(paintSize.height()),unsigned(kernelSize.width()),
        unsigned(kernelSize.height()),unsigned(result.isAlphaImage()),unsigned(m_effect->edgeMode())},compute);''')
    return text

if __name__=="__main__":
    source,output,header=map(Path,sys.argv[1:])
    output.write_text(optimize(source.read_text(),header))
