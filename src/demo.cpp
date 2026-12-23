// Everything here is invented. The covers, texts and recorded wave levels are the mockup's.
#include "demo.h"
#include <d2d1_3.h>
#include <d2d1svg.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <algorithm>
#include <cmath>
#include <string>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")

const Song kSongs[3] = {
    { L"Slow Harbour", L"Marin Vale", 269, 177, true, 0xffc15e, 0xff5e8a,
      "<rect width='64' height='64' fill='#ffc15e'/><circle cx='42' cy='27' r='13' fill='#fff0b8'/><path d='M0 36c11-5 21 4 32 0s21-5 32 0v28H0z' fill='#ff5e8a'/>"
      "<path d='M0 47c11-5 21 4 32 0s21-5 32 0v17H0z' fill='#7a3fd6'/><path d='M13 45l10-19v19z' fill='#2b1b5e'/>" },
    { L"Glass Orchard", L"Nine Hollow", 214, 64, false, 0x2ee6a6, 0x2ba8ff,
      "<rect width='64' height='64' fill='#0f5f56'/><circle cx='21' cy='23' r='15' fill='#2ee6a6'/><circle cx='44' cy='27' r='13' fill='#2ba8ff'/>"
      "<circle cx='32' cy='43' r='14' fill='#c9ffe4'/><path d='M30.5 64V41h3v23z' fill='#08332e'/>" },
    { L"The Night We Drove Past Every Lighthouse on the Coast (Reprise)", L"Juniper Ash, Marlo Penn & The Quiet Kites", 327, 41, true, 0xff6bd6, 0x8c7bff,
      "<rect width='64' height='64' fill='#221a66'/><path d='M23 19L64 1v27z' fill='#ffe27a'/><path d='M15 60l4-37h8l4 37z' fill='#ff6bd6'/>"
      "<rect x='17' y='14' width='12' height='9' fill='#fff'/><path d='M0 52c12-6 22 4 34 0s20-6 30-2v14H0z' fill='#6f7bff'/>" },
};
const wchar_t* const kWords[8] = {
    L"Tide comes in on paper feet", L"counting every harbour light", L"I kept your name in the salt air", L"we were quiet, we were wide",
    L"somewhere past the breakwater a radio keeps singing to no one at all", L"the lantern swings above the pier",
    L"and the morning takes its time", L"one more boat and then goodnight",
};
const wchar_t* const kProjects[3] = { L"lantern-shop", L"harbor-api", L"field-notes" };
const wchar_t* const kAsk =
    L"Run the migration on the staging copy before the tests? It adds two columns to the orders table, fills them from the old notes field, and can be rolled back.";

std::vector<uint32_t> art(const Song& song) {
    using winrt::check_hresult;
    winrt::com_ptr<IWICImagingFactory> wic;
    winrt::com_ptr<IWICBitmap> bitmap;
    winrt::com_ptr<ID2D1Factory> d2d;
    winrt::com_ptr<ID2D1RenderTarget> target;
    winrt::com_ptr<ID2D1DeviceContext5> dc;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    check_hresult(wic->CreateBitmap(192, 192, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2d.put_void()));
    check_hresult(d2d->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
    check_hresult(target->QueryInterface(dc.put()));
    const std::string svg = std::string("<svg xmlns='http://www.w3.org/2000/svg' width='192' height='192' viewBox='0 0 64 64'>") + song.art + "</svg>";
    winrt::com_ptr<IStream> stream;
    stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(svg.data()), static_cast<UINT>(svg.size())));
    winrt::com_ptr<ID2D1SvgDocument> doc;
    check_hresult(dc->CreateSvgDocument(stream.get(), { 192, 192 }, doc.put()));
    dc->BeginDraw();
    dc->DrawSvgDocument(doc.get());
    check_hresult(dc->EndDraw());
    std::vector<uint32_t> pixels(192 * 192);
    check_hresult(bitmap->CopyPixels(nullptr, 192 * 4, 192 * 192 * 4, reinterpret_cast<BYTE*>(pixels.data())));
    return pixels;
}

// ---------------------------------------------------------------- the recording

namespace {

// 1200 frames x 6 bands at 60 a second, one base64 digit each (the mockup's window.LV)
const char kRecording[] =
    "AAAAAASUSGDFxjePPe7gdPWn8lnSZl+qtZei+ptYdi+orVbw/lpTY0+inRVz/fmQTy+fkRRw/nqdRt+nvkUq/m1qVl/l1qVo/s0pVp+y0nUn+20kTk/2ziSg/10gQc/01dPc/z3bOi/y2aNf/x1aMb"
    "/w0YLY/vzVKW/szTIZ+qyRIl+owPHl/mvNGk+jtLFf/hsKFc+frJEY/frNIk+gwRLo/fwQLl/ewORi+evMTe+dvMWa+evOYb/evRYh+euTYf/euTXd+ftSXb/itRWZ+htPUX/gtNSh+fsMQf+hqKOc"
    "+zpJMY+7oILV99tYLU970kPi940lRk821lQi801lPf8x1lNc8v2nLZ8v1pKW8r1mJU7o0jIR7myhHU8jwfHf8gudGn8dsaGp8aqXKt8XnVJs8UlSIo9SiRHk8QhQGg8XgPFd8joRGm8lzcIm9l1fIk"
    "9o0fHh9nydHd9kvbGZ+gtZFW+drZEV+dtZGU+dygST+hxgSW+gvfPm+dtiOt+aqlMx+YokLz/boiKx+htiSt/kyiXq+lxhWp/1wgUt/0tdSs/xpZQq9slXOn9nhWMk8idVLg6eaVJe3cYUIc2cXTHZ"
    "1dfRGW1ciPGT0clNFRzckMEPzcjKENybhJDMyZeJDKxWbQDJxUXPCIxRVOCHxPWNCXxNbMCWxNkSBVxOmVBSxNlTBQxLjRBOxKiPBQxJhPBSxNiUBQyRodEOxSoiKMyVohKLyamfJKydmeITydmdHR"
    "ycpcGPycobFNycmgVTybnqlgyblpqnzZloomyYkmmlzcpkjkzgsjgi0iwhegziwgcfzhwfZezhweXbzhvdWYzgtcUVzdrbST0bpaRS0YnaPX0VlZNV0TjZMU1RhYLT0YhXJR1diXIP2xlWHN8wjTHM"
    "8viRGK5uePFJ4qaNEI2mXLEU1jUKIZzhTJMYwgUIUVseTHZTpdSGZRkbRFXPgYRFUNcVPESMZSNEQKWQMDOJTOKDMIRNJCLMPLICMbNPHCMbLgICLZKjJCKWJhIBJTIdHBIRHaGBHPGXGBGNFWUDFL"
    "FZfHFKEcmKEJEbrREIDbsXDHLftaDGuvsZCF6uqXCF5qlUCG3lgSCR2hdPBY0dZOBbzZWMBcxXULBbubbJBYrdbIBVnfcHBSigbGBQkriGBO3xjFHM8ujEPL6riERK4pgDPJ3mfDNH1idDMH0eaCKG"
    "xaXCJFtXUCIEqUSCHEmSQBGDhQPOFGvqcZFF6pbZEF6mZYEE3hYXDE2dWVDD1aTSDDzXRQCCxUQPCCvSQSCCrPUYCCoOWbBBjMWdBBfLVeCBbJUeDBYITdDBVHRcCBSGPaCBQGNZCBOFLWCBNEKTBA"
    "LEJRBAKDKPBEJDLNNPITRMPRHjaKRQGpgJVQFpgIVPFofHTYMmcGRlLiYFPpKeWFNpJaTEMpHYREKpHcSDLnGlbDNkFlaDLgGjXCKcHfUCJZGbSCIWFYQCHTFVOBGSEUNBFTEfbKFTDimYERDjufER"
    "CivkGQCgyoJPCfynLPCexnQPBdwmSPBcujRNBaqfPMBXmcNKBVlbNJBUtiTMBRumVMBPwlUKBWvjTJAcrfQIAjnbOHAqlYNGApmWMFAopWNFAmtZPEAmtaPEAltaODAprYODArqYODArpXNCAqpWMC"
    "ApvVLCAowXJCAnvXICAmsVHCAjrnhaKirutnmhqttrzfqqrr3epopp3lunno4lyolm4kxnjl5iyphl5hypgj5gxpfh5fvoee5etmca5cskaX5bujZd5bxjad5bwjac6avhZf6YsgXo6VqfVt6ToeTt"
    "7RmdSs6PlcQp6fkcPm6kxgPj6jylOh7jyjOf6ivgMg7gscLe7doZKa8amWIX7XkTHU8XjRHS7ZrPGb7dyPGb7h2ZFa7j2aFY8n1cGW7tybOU8vvdPd8wubRl9wtaRj8vtZcg9usXlf8usVld8tsTkb"
    "8ssRjY8qrPgV9opNdT8moMaQ9loKYO9knJVN+kmISO+jkHQV+hjGOf9diFNr+ZgFLw9WeEKx9VeEJ0+UmDIz+eqGPx+jxVau+hxZbq+hxaan+gwYXl/dvVVk+atTSi/XsRQe+YsSPb+f0jXa/g5paY"
    "+g5sch/f6wcg/e5vae/e4tZc+i3qYb/k1oWa+lzlWk+lykXo+l2jXm+l5iWl/k6hVl+k6fUi/k6hTh+j5pRj/i3mPg+f1jNd/dygLi+bxdKg/avcJd+aucLi+augQh+ezlTe+eyjSe/dwhQn+avdOq"
    "/XtbMu+WsYLu/brXKs+eqWJr/dpWIq+dnVHq+amUHt+XlVGy+UkVFy/SjTFx+ZjSMw/erWgu+esVkr/irUjq+orTgn/rrSdj+rpSaf+pnZWb+plZUa+ojbRh/njaPi/nmZNh/quYMf+p3XLd/p4fLc"
    "+n6nKZ/m6oJX+k5nIU+i1nHR+exlGP+buiFO/athFM/ezkKL/e1kPL+e1kSJ/d0kSI+mziQH/oxgPG/4zfOe/3xeNd/0udNa9ytbOZ7vrZOY8tpXNV7qpWMU6opXMU4mrdMS3jreMR3gqdLU2epcKR"
    "1cmbJP0ajZIU0YgWHSzWdVGQzUbVFOzSaaSPzXjpkfydjprmycroqmzatmnmzZtmlkzYtmijyXtlghyXtlegzYukcf0Yujbd0XshZczVqgXczUoeVczSncTd0UmcSd0YnbRb0YlaRXzXkZPVzVhXNS"
    "0TeWLQ2rkVLb8viUJa9tkVIY7rlWHV4omVGT4lkTGQ4hgRFR3dcPFV2aZNFY2abMEW1ZfTFT0ZibIRzYkfIPyWkfITyVjeHRyTgaGPxScXFNxQZUFMwPWSEKwOWQEXwSaPDXwXdPEVwZfOMTwZfMOR"
    "vZfLOPwZeKORxZeIOSxYeHNQwXeGLOwWeGKMwVeHJLxYdKIK6wmRHT9ukRGR8qhQFP7mfOFN8hdNEL7ecLFK6cbKFY4aaKIY2YaNKW2XaPKT1WZQMR0VXVMPzlcVMS7ucUMS7sZTLQ7oXQJO5kWPIM"
    "6gWPHL5gcPHL4goSLT2drWLR1drWLP0coUJOzZjTIMyXfTHK0rhRGJ8rfPGI8peNFH6mgMEG5kmVEG5hoZDG5fobDF3dobGF1cnaHE0alYGE0XhWFEzVeTFDzTcREDySaPEDyaaNDCxaZMDCxWWKCC"
    "wUTJCCwRRICBwRQHCBwcZHBFwboSFIvbnXFIwamXEIvakVELwYgTDZwVcQDcxSZODcwQWNCdxOVLCdwYcPCawYkbCXwXkdBUwWjcBSxWgZBPxUcWBOxSZUBMxQYRBLyOXPBJxMWNBIyLVMBIxPTKAH"
    "xZXMEIycbPNJxeZNTIyeYLUHydYKUGzcXJSGyaXIQFzZWHOEyWXGNEzUaFLDyTZFKDzSXFJDzQUEICyOSFHCzMRIGCzLQIFC0JPIFB0IOJEB0HUJGB0GWIJB0GWIKB0FVIJB0ETHJB0ESHIB0DQGHB"
    "1DPLGA0ITNFA1NZPFA1bjREB2hsREG1hvREG1huRDF1gsibW1gsqpi1fqppl1enmol2gqlmj1fxlji2exogh2dxnef2dymdd2bzmbb2aykZZ2YviXW2WshVT2TofSR2RleQP3PieON3OfdNN3McdTg"
    "3LacTq3JXaRq3IVXPq3HSVNq3GQSLp3SbRLm3VrSWj3UqRVf4UpRVc3UmPTY4RiNQV4PeMOT5NaKNR4MXJLP5UXIKN4fXLWL4kXKgK5kVJhJ4jUIgI5iSHcH5iQGYG6hVFVG9ygGUU+vdFRe9sZFQe"
    "8pWEPe7mUEOc5lSDNZ4kRDNW2iPCOT1gNCOR0dLCNPzcLCNNzZPBLMzhVBKK6pVBJJ+nTBII9iRBHH8fRBGG7jVBFF5lbBFF3jfCJE2hfBOE1giBQD1fmBQD0elBODzejBMC3piELC9pgEJC8ndEIC"
    "7kbEHB7jgIGB6inRGD5hoTGD5goSJC4gnQJC3nlPIC2rkNHC1rhMGC1sgKGB7xhJFB7woIEH7tsIEH5rsLEH3psNDG2nuRDG5luTDF5itSDF4grRCE3cpPCE3alOCD2XiNCD2VeMBC2UcPBC1UccIF"
    "1TgcLE1RebKE1QdZJD1WaXID0YaWJC0XgaRC0XiaRE0biZQD0chXON0beUNa0YcSLf0VaQKi0SYPJl0QXOIj0UaVHh1UgeJd1UgdIZ1TfbHW1ReZGU1QcWGR1ObUFP1NaSEN1MYSEM2XYUDK2dhUDJ"
    "2gqTDJ2gxSCI2gyRCH2d0QCG2a3QCG2Y3QBF2Y2QBE2X1RBE2WzRBD3WvQBD3VsPBD3VpXCC3VofFG3VniGK3UnhFJ3UleFQ5kkaEZ9xkXEZ+viUDZ9rgTDY9ofSDW+mkWCT+kmbCR8imaCP7gjZCN"
    "7egXBL7cdWBK7bcVBJ6ZbUBI6ZicBH6blhIG5alhOF1ZjfOFvcgcMEpfeYLEkfdVKDgedVJDcdibJEZckeJEWbkeIETbkdHDRajdGDPaicGCNagZFCLYcWECKVZTECJTWRDBIRTPHTHPRNOeGPTMOc"
    "FZfKNZFYdJLWEWZIKTETWHJRDRUGIPDSTGHNCTZPNMCUgWRLCbmWRKCalUPICYlSOHHXkSMHKWjSLGLUjXJFMWmgIELauoKEJZyoODIYxoUDHYwnVDGXukUCGXqhRCFUmdPCESiaNCEQeXMCDOaULY"
    "DMXSMnDLUPQsCKSOQrCOQMQqCXOLPnCaNJOjBbQIOfBbSHRcBaRGTZBaQGTWBaPFRTBbOEQRBbNEOPBaMDMNBZKDLMAYJDJKAVICIJASHCHIAQGCGHJXPIGGOXYPFFPXcVEFWXecEEWZjfEEUZifED"
    "SXigDDRWhhDDPVfhDCNUefCCMSacCCKQXZCCJOUXCBIMSWBBHLSZBBGJRZBBFIRZBBFHRZBBEGRbBBEGQcBBDFPcBBDENbBADEMaAACDLZAACDKXAACDJUAACCISAABCHPAABCGOAABCFMAABBFKAA"
    "BBEJAABBEIAABBDHAABBDGAABBCGAAABCFAAABCFLNAKNEPPSiaHVOhsdLXOsvdLXOwvdKXNvvcIXMtubHXPpsaGVWkqXGTXgoUFRZclRETmZhPEZwWdODdwVfODdudrZDdrcucCcnbscCaiZrZCXe"
    "WoWCUbTjUCSXRgTOQXPeZPOWPllZNUNvvfLTO01jKSO01nKRP13mJRP15mJQN17mJPQ07lLPPz6lOPNy5kROOz5jVOOy5hYOMx4fbNKw3daMOv2aXKN00XVJM2zVTIK2zVRHJ2zXQGI2ydOGH20hMF"
    "G1zgLEF1yeJEF11bIDK02YHDSz0VGDZyyaGDZy2gGDXx7jKDVw8jQGTv7iTNYv5smkYu5301kt32360q10258nyxz48jvvw29isttz+lrrrx+lrrou+rxqms+y1qlp+w6pjm+s9qik+q8qhh+q9qgf"
    "+q9pfd/q8oeb/p4ncY/p1maV/nzlYT/qxkXR/wxjVP/zwjTN/yuiSM/2uhRK/5zhTJ/63mWJ/53qXI/22qWI/06sVJ+x6sUI+t6sTK+t6qRJ+s4oPK+r1mNR/pxkMX/kshKZ/goeJZ/cjaIZ/ZfYHY"
    "/WbWGZ/bZTFa/gbSFZ/jjREX/ntWEV/pxYGU/q1cJT/q2gMS/o2jOR/n2nOQ/q2oOP/q1oNO/n2pON/m2pOM/o1tPL/r1uPK/s0tPJ/s0tPJ/q2tOI/p1tOH/p1tNG/o2sNG/n2rNF/m1rME/m1pNE"
    "/m1pND/u0nMD/yzmLD/0ylKD+2xjIC+1whHC+0ufHC/0sdGF/0pZFK/znWER/wkUEX+tkSDb/roQDd/pqQDf/nrQCf/mrPCe/lqQCd/koPCc/knOGg/ipRLn/htUOo/gsYRo/qsZRn/wsaRm/vsdQj"
    "/urdQf/uriPd/urhPa/tyiOY/w3jOW/x2kNU/y2kNT/z1nNR/y5rRR/y4rVR/x3raS/w3qdT/w2odV/v2ndV/v1mcV/w1lba/w0jZh/vzhXp/uxgUs+svfSs+sueQr+rtdOl+pscMh+orbLd/nraMa"
    "+txaYW/s2adU/s2ZdS/v2XdQ/tzWZO/rwVWN/quVUL/ptVSM/qzWSP/u5fTP/v6mTP/u6pRO/t5nPM/34lNL/20gMK+yvdKJ8usaJH7qpYIH7mpWHG7jpWGF6hqVFE4gqVFE3gpTFD2gnQED1fmPED"
    "1emODC4voODC9uoNCC8tnQCC7rjQCB7mgQCB6idPCB4ebNBB3caNBB3aZNBB2ahMBB1fjPBBzgohaVyjqmlf5urllf7tqijf6rpggd4qofeczqrdbbzqrdZZ3oscXX3ntbVV2lubTT1ktbRR1itbPO"
    "0hsaON0gqZML0koZLK0pmYKJzrmXIIzrlWHHzpkVGGzphTGFzpgRFFxrfQEEtrkQEEoqmPDDjpmPDDfomPDCbmlPCCYjlOCCVikNCCShiLCJQfeKEUOcaJIdNYXIJgLVUHLhKTSGNjJRQFNlHOOFNl"
    "HNMEMkGMMEMjFPWGLgFffLJcEkmOIYDkmWHVDimWGTDfoWGRCdnXFPCcoXENCfoXELCjnWDKBjoWDJBipWDIBhpWCHHgpWCGIfrXCFKgsZCFLfrZCELfraCEPhraBDZkrZBDimqYBCmmqYBCmoqXBC"
    "koqXBCgmqWBBclqWBBZkqVBBWmpTABTrnSABRslQABPrjOCJNphNFTMmeLKbKibKLfJeXJLiIaVILiHXSHNhlpdGMi3ucFLh9saFKf7pYEJb6mYEIY6lZDHV4jZEGT0gbGFQzecHFOyddIENxcdLEL"
    "wbcLDKwYcNDJvWfMCIvUfPCHuSdPCJuQeOCUtOdOBatNdNBdtNdOBctUjQBZtWoQHWtanQHUtcmPGRtekPFPtdjNFNthiMEMtjhNEKulhNHJtlgNJIujeMIHuhdMHGuebLGFucZKFFuaYKFEtfYJFE"
    "undIEDuomHEDunlHDQunlHDUuliNCXujfRCguecQCnvbZOCpuYXMBpvVWLBpvSUKBpvQSJBqvQQHBpvXSHBmvceMChvanTCdvaqZCavetYCXwetXCUwcsVCSwarUCPwnsTCO7rrSCM6qqRCL5qqQCJ"
    "1poPBIynlOBH0khNBG1geNBG1ccMBFzbfNBEzcmUBEycqWBDycqZBDxcrYADxcqXACxboWACxYlUACxVjZRMwUjmicxUimnjwUhkmjxZkikiwephhgxgphefxfpgcdxeogZaxeofXYxgneVWxhmdTT";
constexpr int kFrames = 1200;
static_assert(sizeof kRecording == kFrames * 6 + 1);

// As the mockup maps it: each band on its own running range, then onto the iPhone's outline.
std::vector<float> wave() {
    constexpr float outline[6] = { .63f, .38f, .81f, .58f, .47f, .16f };
    const std::string digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<float> raw(kFrames * 6), out(kFrames * 6);
    for (int i = 0; i < kFrames * 6; ++i) raw[i] = digits.find(kRecording[i]) / 63.f;
    for (int b = 0; b < 6; ++b) {
        std::vector<float> norm(kFrames);
        for (int f = 0; f < kFrames; ++f) {
            float lo = 1, hi = 0;
            for (int i = -90; i <= 90; ++i) {
                const float v = raw[(f + i + kFrames) % kFrames * 6 + b];
                lo = std::min(lo, v), hi = std::max(hi, v);
            }
            norm[f] = (raw[f * 6 + b] - lo) / std::max(.08f, hi - lo);
        }
        std::vector<float> sorted = norm;
        std::nth_element(sorted.begin(), sorted.begin() + kFrames / 2, sorted.end());
        const float m = sorted[kFrames / 2], o = outline[b];
        for (int f = 0; f < kFrames; ++f)
            out[f * 6 + b] = norm[f] <= m ? o * std::lerp(.25f, 1.f, norm[f] / m) : std::lerp(o, std::min(1.f, o * 1.6f), (norm[f] - m) / (1 - m));
    }
    return out;
}

}  // namespace

// ---------------------------------------------------------------- the player and the sessions

double Demo::pos(double now) const {
    return std::clamp(start + (music == Music::Playing ? now - since : 0), 0.0, kSongs[song].dur);
}

void Demo::play(Music to, double now) {
    start = pos(now), since = now;
    music = to;
}

void Demo::pick(int which, double now) {
    song = which;
    start = kSongs[which].pos, since = now;
}

void Demo::claude(Claude which, double now) {
    later = which;
    due = now + 3;
}

void Demo::open(const std::string& id, double now) {
    for (size_t i = 0; i < sessions.size(); ++i) {
        if (sessions[i].id != id) continue;
        if (sessions[i].state == ClaudeState::Needs) sessions[i].state = ClaudeState::Working, sessions[i].since = now;
        else if (sessions[i].state == ClaudeState::Done) sessions.erase(sessions.begin() + i);
        return;
    }
}

bool Demo::tick(double now) {
    bool changed = false;
    if (music == Music::Playing && pos(now) >= kSongs[song].dur) {  // the song starts over
        start = 0, since = now;
        changed = true;
    }
    if (now >= due) {
        due = std::numeric_limits<double>::infinity();
        const auto one = [&](const char* id, int project, ClaudeState state, double at) {
            sessions.push_back({ id, kProjects[project], state == ClaudeState::Needs ? kAsk : L"", state, at });
        };
        sessions.clear();
        if (later == Claude::Working) one("a", 0, ClaudeState::Working, now);
        if (later == Claude::Done) one("a", 0, ClaudeState::Done, now);
        if (later == Claude::Needs || later == Claude::Two) one("a", 0, ClaudeState::Needs, now);
        if (later == Claude::Two) one("b", 1, ClaudeState::Working, now - 252);
        changed = true;
    }
    return changed;
}

double Demo::nextWake(double now) const {
    if (music != Music::Playing) return due;
    double next = std::min(due, now + kSongs[song].dur - pos(now));
    // just past the next line, so that it is the next one when we look
    if (kSongs[song].lyrics) next = std::min(next, now + 4.2 - std::fmod(pos(now), 4.2) + .001);
    return next;
}

int Demo::line(double now) const {
    return kSongs[song].lyrics ? static_cast<int>(pos(now) / 4.2) % 8 : -1;
}

void Demo::levels(double now, float (&bars)[6]) const {
    static const std::vector<float> table = wave();
    std::copy_n(&table[static_cast<int>(pos(now) * 60) % kFrames * 6], 6, bars);
}
