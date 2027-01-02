// Exercise the exact embedded PTX on a real device before AE export/dithering.
#include "../plugin/gpu/Device.h"
#include "mydot/render.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <chrono>
#include <string_view>
#include <stdexcept>
#include <vector>

using namespace mydot;

namespace {
struct Driver {
    HMODULE lib=LoadLibraryExW(L"nvcuda.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    void *context=nullptr, *device=nullptr, *input=nullptr, *output=nullptr;
    gpu::Pyramid* pyramid=nullptr;
    void* cache=nullptr;

    template<class... Args> void call(const char* name, Args... args) {
        int (*f)(Args...);
        const auto fn=GetProcAddress(lib,name);
        std::memcpy(&f,&fn,sizeof(f));
        if (!f || f(args...)) throw std::runtime_error(name);
    }

    ~Driver() {
        gpu::dispose(device);
        // The standalone test owns the context and all its allocations.
        if (context) {
            try { call("cuCtxDestroy_v2",context); }
            catch (...) { std::cerr << "Context teardown failed\n"; }
        }
        if (lib) FreeLibrary(lib);
    }
};

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

using Pixel = std::array<float,4>;
constexpr int width=139, height=91, pitch=144;
constexpr size_t bytes=pitch*height*sizeof(Pixel);
constexpr int stride=pitch*sizeof(Pixel);

void initialize(Driver& driver,bool portableOnly=false,bool timed=false) {
    driver.call("cuInit",0u);
    driver.call("cuCtxCreate_v2",&driver.context,0u,0);
    const auto start=std::chrono::steady_clock::now();
    driver.device=gpu::create(driver.context,portableOnly);
    const std::chrono::duration<double,std::milli> elapsed=std::chrono::steady_clock::now()-start;
    check(driver.device!=nullptr,"Module setup");
    check(!portableOnly || !gpu::usesNativeCode(driver.device),"PTX path");
    if (timed)
        std::cout<<(gpu::usesNativeCode(driver.device) ? "cubin" : "ptx")<<","<<elapsed.count()<<" ms\n";
    driver.call("cuMemAlloc_v2",&driver.cache,size_t(gpu::cacheLimit+256));
}

void exercise(Driver& driver) {
    driver.call("cuMemAlloc_v2",&driver.input,bytes);
    driver.call("cuMemAlloc_v2",&driver.output,bytes);
    std::vector<Pixel> source(pitch*height), cpu(source), gpuResult(source);
    for (int k=0;k<pitch*height;++k) {
        const float a=(k%17)/16.f;
        source[k]={a,k%7 ? .125f : 2.75f,k%13 ? .875f : -.25f,(k%11)/10.f};
        std::reverse_copy(source[k].begin(),source[k].end(),gpuResult[k].begin());
    }
    driver.call("cuMemcpyHtoD_v2",driver.input,gpuResult.data(),bytes);
    const Image img{source.data(),width,height,stride,Depth::F32,2,4,AlphaMode::Straight};
    const Output dst{cpu.data(),width,height,stride,Depth::F32,7,5,AlphaMode::Straight};
    gpu::Work w{};
    Params p;
    p.shape=Shape::Custom;
    check(gpu::prepare(w,p,1,1,160,110),"Custom on GPU");
    const gpu::Surface texture{driver.input,width,height,stride,2,4};
    driver.call("cuMemAlloc_v2",&driver.pyramid,gpu::scratchBytes(texture));
    p.shape=Shape::Circle;
    p.spacingX=p.spacingY=.1;
    check(gpu::prepare(w,p,1,1,160,110),"Dense grid on GPU");
    check(w.mode==gpu::Mode::Solid,"Opaque overlapping circles");

    int cached=0, periodic=0;
    float peak=0;
    for (int n=0;n<168;++n) {
        const double sx=n%3==0 ? .5 : 1, sy=n%4==0 ? .5 : 1;
        const int lx=int(160/sx), ly=int(110/sy);
        p.shape=n<75 ? Shape(1+n%5) : (n<100 ? Shape::Custom : Shape(1+n%6));
        p.mask=Mask(1+n%3);
        p.sizeMode=SizeMode(1+(n/5)%3);
        p.rotation=Rotation(1+(n/3)%3);
        p.invertMask=n%7==1;
        p.invertSample=n%4==1;
        p.size=n%9==1 ? .3 : 13;
        p.roundness=.67;
        p.color={.14f,.98f,.75f};
        p.angle=31.25;
        p.opacity=.71;
        p.onOriginal=n%2==0;
        p.centerX=76.25/sx;
        p.centerY=43.5/sy;
        p.spacingX=12;
        p.spacingY=13;
        p.gridAngle=11.7*n;
        p.seed=-373+n;
        p.randomX=3; p.randomY=1;
        p.randomHue=45; p.randomValue=.11; p.randomSat=.17;
        p.randomSize=.4; p.randomOpacity=.43; p.randomAngle=77;
        auto& e=p.effector;
        e.enabled=true;
        e.x=79.25/sx; e.y=53.75/sy;
        e.field=Field(1+(n/5)%5);
        e.angle=n%2 ? 90 : -63.7;
        e.diameter=95;
        e.falloff=n%4 ? .74 : 0;
        e.size=.62; e.opacity=.19; e.rotation=177; e.hue=91;
        if (n>=90) {
            p.randomX=p.randomY=.25;
            p.spacingX=.6; p.spacingY=.83; p.size=1.72;
        }
        if (n>=100) {
            p.randomAngle=p.randomSize=p.randomOpacity=p.randomSat=p.randomHue=p.randomValue=0;
            p.randomX=p.randomY=0; p.rotation=Rotation::Fixed;
            p.sizeMode=SizeMode::Fixed; e.enabled=false;
        }
        if (n>=120) {
            p.size=n>=132 ? .35 : 5.5;
            p.spacingX=19.25; p.spacingY=18.375;
        }
        if (n>=144) {
            p.gridAngle=0;
            p.spacingX=n<156 ? 8 : .5;
            p.spacingY=n<156 ? 6 : .75;
            p.size=n<156 ? 3.37 : 1.52;
            p.centerX=n<156 ? -7.125 : -7.487; p.centerY=17.25;
        }
        check(render(p,{img,img,img,img},dst,{sx,sy,nullptr,nullptr,lx,ly})==Status::Ok,"CPU render");
        check(gpu::prepare(w,p,sx,sy,lx,ly),"Unexpected CPU fallback");
        w.source=w.mask=w.map={driver.input,width,height,stride,2,4};
        w.selectedMask=1;
        if (p.shape==Shape::Custom) { w.custom=texture; w.pyramid=driver.pyramid; }
        w.dst={driver.output,width,height,stride,7,5};
        auto compare=[&]() {
            check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"GPU render");
            driver.call("cuMemcpyDtoH_v2",gpuResult.data(),driver.output,bytes);
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                const int k=y*pitch+x;
                for (int ch=0;ch<4;++ch) {
                    const float error=std::abs(cpu[k][ch]-gpuResult[k][3-ch]);
                    if (!(error<=.00001f)) {
                        std::cerr << "case " << n << " at " << x << "," << y << " ch " << ch
                                  << " CPU " << cpu[k][ch] << " CUDA " << gpuResult[k][3-ch] << '\n';
                        throw std::runtime_error("Straight F32 pixel mismatch");
                    }
                    peak=std::max(peak,error);
                }
            }
        };
        compare();
        if (const auto count=gpu::cacheBytes(w)) {
            check(count<=gpu::cacheLimit,"Cache size");
            w.cache=driver.cache;
            auto* guard=static_cast<char*>(driver.cache)+count;
            driver.call("cuMemsetD8_v2",guard,(unsigned char)0xa5,size_t(256));
            compare();
            std::array<unsigned char,256> tail{};
            driver.call("cuMemcpyDtoH_v2",tail.data(),guard,tail.size());
            check(std::all_of(tail.begin(),tail.end(),[](auto v){return v==0xa5;}),"Cache overflow");
            if (w.mode==gpu::Mode::General) ++cached;
            else ++periodic;
        }
    }
    check(cached==90 && periodic==24,"Cache paths not exercised");
    std::cout << "PASS 168 FP32 comparisons + " << cached << " cached + " << periodic
              << " periodic, peak absolute error " << peak << '\n';
}

void denseStars(Driver& driver) {
    std::vector<Pixel> reference(pitch*height),result(reference);
    const Output out{reference.data(),width,height,stride,Depth::F32,-4,11,AlphaMode::Straight};
    for (int n=0;n<12;++n) {
        Params p;
        p.shape=Shape::Star; p.mask=Mask::None;
        const double scale=n%2 ? 1 : .5;
        p.spacingX=.8/scale; p.spacingY=(n%3 ? .8 : .92)/scale; p.size=1.8/scale;
        p.seed=n-5; p.centerX=(70.123+n*.173)/scale; p.centerY=45.047/scale;
        p.randomX=p.spacingX*.14; p.randomY=p.spacingY*.14; p.gridAngle=17.5+n*14;
        p.color={.17f,.73f,.95f}; p.opacity=.72; p.randomAngle=58; p.randomHue=37;
        p.randomSize=.21; p.randomOpacity=n%2 ? 0 : .3;
        auto& e=p.effector;
        e.enabled=true; e.size=.48; e.rotation=107; e.x=70/scale; e.y=45/scale;
        e.diameter=54/scale;
        const int w=int(width/scale),h=int(height/scale);
        check(render(p,{},out,{scale,scale,nullptr,nullptr,w,h})==Status::Ok,"Dense star CPU");
        gpu::Work job{};
        check(gpu::prepare(job,p,scale,scale,w,h),"Dense star prepare");
        job.dst={driver.output,width,height,stride,-4,11};
        const auto size=gpu::cacheBytes(job);
        check(size && size==size_t(job.rows)*job.cols*gpu::starBytes,"Dense star compact cache");
        auto* guard=static_cast<char*>(driver.cache)+size;
        driver.call("cuMemsetD8_v2",guard,(unsigned char)0xa5,size_t(256));
        for (int cached=0;cached<2;++cached) {
            job.cache=cached ? driver.cache : nullptr;
            check(gpu::render(driver.device,driver.context,nullptr,job)==gpu::Result::Ok,"Dense star draw");
            driver.call("cuMemcpyDtoH_v2",result.data(),driver.output,bytes);
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) for (int c=0;c<4;++c) {
                const int k=y*pitch+x;
                check(result[k][3-c]==reference[k][c],"Dense star pixel drift");
            }
        }
        std::array<unsigned char,256> tail{};
        driver.call("cuMemcpyDtoH_v2",tail.data(),guard,tail.size());
        check(std::all_of(tail.begin(),tail.end(),[](auto v){return v==0xa5;}),"Star cache overflow");
    }
    // Exercise real 256 px tile boundaries, both partial edges, a mid-frame
    // abort and replay with the same device storage.
    constexpr int sw=519, sh=269, step=sw*sizeof(Pixel);
    std::vector<Pixel> expected(sw*sh),actual(sw*sh);
    void* large=nullptr;
    driver.call("cuMemAlloc_v2",&large,expected.size()*sizeof(Pixel));
    Params p;
    p.shape=Shape::Star; p.mask=Mask::None;
    p.size=1.8; p.spacingX=p.spacingY=.8; p.gridAngle=17.5;
    p.randomAngle=58; p.randomHue=37; p.randomSize=.21; p.randomX=p.randomY=.112;
    p.centerX=257.124; p.centerY=132.731; p.color={.17f,.73f,.95f}; p.opacity=.72;
    p.effector.enabled=true; p.effector.x=260; p.effector.y=134;
    p.effector.size=.48; p.effector.rotation=107; p.effector.diameter=160;
    const Output dst{expected.data(),sw,sh,step,Depth::F32,3,-7,AlphaMode::Straight};
    check(render(p,{},dst)==Status::Ok,"Star seam reference");
    gpu::Work w{};
    check(gpu::prepare(w,p,1,1,sw,sh),"Star seam prepare");
    w.dst={large,sw,sh,step,3,-7};
    const auto size=gpu::cacheBytes(w);
    check(size && size<=gpu::cacheLimit,"Star seam bounded cache");
    auto* guard=static_cast<char*>(driver.cache)+size;
    driver.call("cuMemsetD8_v2",guard,(unsigned char)0xa5,size_t(256));
    w.cache=driver.cache;
    int polls=0;
    auto cancel=[](void* v) { return ++*static_cast<int*>(v)==2; };
    check(gpu::render(driver.device,driver.context,nullptr,w,cancel,&polls)==gpu::Result::Cancelled,
          "Star batch cancellation");
    check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Star seam replay");
    driver.call("cuMemcpyDtoH_v2",actual.data(),large,actual.size()*sizeof(Pixel));
    for (size_t k=0;k<actual.size();++k) for (int c=0;c<4;++c)
        check(actual[k][3-c]==expected[k][c],"Star tile seam or order");
    std::array<unsigned char,256> tail{};
    driver.call("cuMemcpyDtoH_v2",tail.data(),guard,tail.size());
    check(std::all_of(tail.begin(),tail.end(),[](auto v){return v==0xa5;}),"Tiled cache overflow");
    // The first 256-square footprint exceeds 16 MiB. Require a smaller
    // tile and verify its seams on a denser grid with a negative origin.
    p.spacingX=p.spacingY=.5; p.size=1.2; p.gridAngle=45;
    p.randomX=p.randomY=.07; p.randomSize=.1; p.effector.enabled=false;
    check(render(p,{},dst)==Status::Ok,"Adaptive star tile CPU");
    check(gpu::prepare(w,p,1,1,sw,sh),"Adaptive star prepare");
    w.dst={large,sw,sh,step,3,-7};
    const auto adaptiveBytes=gpu::cacheBytes(w);
    check(adaptiveBytes && adaptiveBytes<=gpu::cacheLimit && w.cols<512,"Adaptive star cache");
    guard=static_cast<char*>(driver.cache)+adaptiveBytes;
    driver.call("cuMemsetD8_v2",guard,(unsigned char)0xa5,size_t(256));
    w.cache=driver.cache;
    check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Adaptive star draw");
    driver.call("cuMemcpyDtoH_v2",actual.data(),large,actual.size()*sizeof(Pixel));
    for (size_t k=0;k<actual.size();++k) for (int c=0;c<4;++c)
        check(actual[k][3-c]==expected[k][c],"Adaptive star pixel drift");
    driver.call("cuMemcpyDtoH_v2",tail.data(),guard,tail.size());
    check(std::all_of(tail.begin(),tail.end(),[](auto v){return v==0xa5;}),"Adaptive star overflow");
    driver.call("cuMemFree_v2",large);
    std::cout<<"PASS adaptive star tiles at 0.5 px pitch and 45 degrees\n";
    std::cout<<"PASS star tile seams, partial edges, cancellation and replay\n";
    std::cout<<"PASS 12 dense star scenes, cached and uncached, pixel exact\n";
}

void straight8(Driver& driver) {
    using BytePixel=std::array<unsigned char,4>;
    constexpr int row=pitch*sizeof(BytePixel);
    std::vector<BytePixel> input(pitch*height),output(input);
    std::vector<Pixel> upload(pitch*height),result(upload);
    for (int k=0;k<pitch*height;++k) {
        for (int i=0;i<4;++i) {
            input[k][i]=static_cast<unsigned char>(k*(17+i*2)+i*39);
            upload[k][3-i]=input[k][i]/255.f;
        }
    }
    driver.call("cuMemcpyHtoD_v2",driver.input,upload.data(),bytes);
    const Image src{input.data(),width,height,row,Depth::U8,2,4,AlphaMode::Straight};
    const Output dst{output.data(),width,height,row,Depth::U8,7,5,AlphaMode::Straight};
    const gpu::Surface base{driver.input,width,height,stride,2,4,8};
    // The last three columns exercise partial four-pixel spans. Include
    // both endpoint alphas, mixed spans, camera crops and cached rendering.
    for (int n=0;n<24;++n) {
        Params p;
        p.onOriginal=true;
        p.mask=Mask(1+(n/2)%3);
        p.color={.153f,.81f,.28f}; p.opacity=n%3 ? 1 : .5;
        p.shape=Shape(1+n%6); p.centerX=34.39; p.centerY=47.25;
        p.size=10; p.spacingX=8; p.spacingY=11;
        p.angle=n*11.87;
        if (n>=12) {
            p.randomSize=.32; p.randomHue=63; p.randomX=1.5;
            p.sizeMode=SizeMode(1+n%3); p.gridAngle=18.25;
        }
        check(render(p,{src,src,src},dst)==Status::Ok,"Byte blend CPU");
        gpu::Work w{};
        check(gpu::prepare(w,p,1,1,160,110),"Byte blend dispatch");
        w.source=w.mask=base; w.selectedMask=1;
        w.dst={driver.output,width,height,stride,7,5,8};
        if (p.shape==Shape::Custom) { w.custom=base; w.pyramid=driver.pyramid; }
        for (int cached=0;cached<=1;++cached) {
            if (cached && !gpu::cacheBytes(w)) continue;
            if (cached) w.cache=driver.cache;
            check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Byte blend CUDA");
            driver.call("cuMemcpyDtoH_v2",result.data(),driver.output,bytes);
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                const int k=y*pitch+x;
                for (int c=0;c<4;++c) {
                    const auto actual=result[k][3-c]*255;
                    if (!(std::abs(actual-output[k][c])<1.e-4)) {
                        std::cerr<<"case "<<n<<" cache "<<cached<<" at "<<x<<","<<y<<" ch "<<c
                                 <<" expected "<<int(output[k][c])<<" got "<<actual<<'\n';
                        throw std::runtime_error("8 bpc straight color mismatch");
                    }
                }
            }
        }
    }
    std::cout<<"PASS 24 straight 8 bpc blends including partial spans and cache replay\n";
}

void stress(Driver& driver) {
    // Odd oversized alpha, padding, an off-center crop, and a one-pixel
    // filament. The first mip uses a stride larger than two.
    constexpr int sw=2071, sh=1091, sp=2080;
    std::vector<Pixel> alpha(sp*sh), packed(sp*sh);
    for (int y=26;y<1081;++y) for (int x=7;x<2060;++x) {
        const float a=x==77 || y==1050 ? 1.f : ((x+y*7)%29)/32.f;
        alpha[y*sp+x][0]=packed[y*sp+x][3]=a;
    }
    void* pixels=nullptr;
    driver.call("cuMemAlloc_v2",&pixels,packed.size()*sizeof(Pixel));
    driver.call("cuMemcpyHtoD_v2",pixels,packed.data(),packed.size()*sizeof(Pixel));
    const gpu::Surface tex{pixels,sw,sh,sp*16,0,0};
    const auto size=gpu::scratchBytes(tex);
    gpu::Pyramid* scratch=nullptr;
    driver.call("cuMemAlloc_v2",&scratch,size+256);
    driver.call("cuMemsetD8_v2",scratch,(unsigned char)0xa5,size+256);
    const Image image{alpha.data(),sw,sh,sp*16,Depth::F32};
    std::vector<Pixel> ref(pitch*height), result(ref);
    const Output out{ref.data(),width,height,stride,Depth::F32,0,0,AlphaMode::Straight};
    Params p;
    p.shape=Shape::Custom; p.mask=Mask::None;
    p.gridAngle=-11.37; p.spacingX=18.37; p.spacingY=20.03;
    p.color={.3f,.5f,.7f}; p.size=13.225; p.angle=78.6;
    gpu::Work w{};
    auto setup=[&]() {
        check(gpu::prepare(w,p,1,1,width,height),"Stress dispatch");
        w.dst={driver.output,width,height,stride,0,0};
        w.custom=tex; w.pyramid=scratch;
    };
    auto compare=[&](Image stamp) {
        check(render(p,{{},stamp},out)==Status::Ok,"Stress CPU");
        check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Stress CUDA");
        driver.call("cuMemcpyDtoH_v2",result.data(),driver.output,bytes);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) for (int c=0;c<4;++c) {
            const int k=y*pitch+x;
            check(std::abs(ref[k][c]-result[k][3-c])<=1e-5,"Stress pixel mismatch");
        }
    };
    setup();
    compare(image);
    p.size=.28; setup(); compare(image);
    p.randomAngle=27;
    p.size=13;
    setup();
    check(gpu::cacheBytes(w)>0,"Stamp cache");
    w.cache=driver.cache;
    compare(image);
    // Clear alpha must discard the previous frame's descriptors and cache.
    driver.call("cuMemsetD8_v2",pixels,(unsigned char)0,packed.size()*sizeof(Pixel));
    compare({});
    w.custom={}; w.pyramid=nullptr;
    compare({});
    driver.call("cuMemcpyHtoD_v2",pixels,packed.data(),packed.size()*sizeof(Pixel));
    p.size=1.06; p.spacingX=.1; p.spacingY=.1; p.opacity=.04;
    p.randomAngle=38; p.randomSize=.06;
    setup();
    int polls=0;
    auto cancel=[](void* ctx) { return ++*static_cast<int*>(ctx)==2; };
    check(gpu::render(driver.device,driver.context,nullptr,w,cancel,&polls)==gpu::Result::Cancelled
          && polls==2,"Cancel between launches");
    compare(image);
    const auto replay=result;
    for (int i=0;i<5;++i) {
        check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Repeated launch");
        driver.call("cuMemcpyDtoH_v2",result.data(),driver.output,bytes);
        for (int y=0;y<height;++y)
            check(std::equal(result.begin()+y*pitch,result.begin()+y*pitch+width,
                             replay.begin()+y*pitch),"Unstable replay");
    }
    // One 4K frame represents over 829 million grid cells. Check both an
    // independent CPU crop and the farthest pixel, with very low opacity
    // so a blank or accidentally solid output cannot satisfy the test.
    constexpr int fw=3840, fh=2160;
    void* large=nullptr;
    driver.call("cuMemAlloc_v2",&large,size_t(fw)*fh*sizeof(Pixel));
    p.randomAngle=p.randomSize=0;
    p.gridAngle=0; p.centerX=1900.37; p.centerY=900.125;
    p.size=10; p.opacity=.0002;
    const Output crop{ref.data(),3,3,stride,Depth::F32,fw-3,fh-3,AlphaMode::Straight};
    check(render(p,{{},image},crop)==Status::Ok && ref[0][0]>.01f && ref[0][0]<.99f,"Dense crop");
    check(gpu::prepare(w,p,1,1,fw,fh),"4K custom pitch");
    w.dst={large,fw,fh,fw*16,0,0}; w.custom=tex; w.pyramid=scratch;
    check(gpu::cacheBytes(w)==sizeof(Pixel),"Decimal pitch period");
    w.cache=driver.cache;
    for (int i=0;i<4;++i) {
        check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"4K minimum pitch");
        for (int y=0;y<3;++y) {
            const auto start=static_cast<char*>(large)+((fh-3+y)*fw+fw-3)*sizeof(Pixel);
            driver.call("cuMemcpyDtoH_v2",result.data(),start,3*sizeof(Pixel));
            for (int x=0;x<3;++x) for (int c=0;c<4;++c)
                check(std::abs(ref[y*pitch+x][c]-result[x][3-c])<1e-5,"4K crop mismatch");
        }
    }
    p.spacingX=.1000001;
    check(gpu::prepare(w,p,1,1,fw,fh),"Near decimal pitch");
    w.dst={large,fw,fh,fw*16,0,0};
    check(!gpu::cacheBytes(w),"Animated pitch snapped");
    std::array<unsigned char,256> tail{};
    driver.call("cuMemcpyDtoH_v2",tail.data(),reinterpret_cast<char*>(scratch)+size,tail.size());
    check(std::all_of(tail.begin(),tail.end(),[](auto v){return v==0xa5;}),"Scratch overflow");
    std::cout << "PASS custom mip, alpha reset, 0.1 px pitch, cancellation, replay, 4K crop and guard bytes\n";
}

void benchmark(Driver& driver) {
    struct Scene { const char* name; int w, h; double pitch, size; Shape shape; };
    constexpr Scene scenes[]={
        {"1080-circle",1920,1080,20,10,Shape::Circle},
        {"1080-star",1920,1080,12,10,Shape::Star},
        {"4k-circle",3840,2160,20,10,Shape::Circle},
        {"4k-dense",3840,2160,6,3,Shape::Circle},
        {"4k-star",3840,2160,12,10,Shape::Star},
        {"1080-custom",1920,1080,12,10,Shape::Custom},
        {"ultra-circle",512,288,.5,1.5,Shape::Circle},
        {"ultra-custom",512,288,.5,1.5,Shape::Custom},
        {"ultra-star",512,288,.8,1.8,Shape::Star}
    };
    constexpr int side=512;
    std::vector<Pixel> pattern(side*side);
    for (int y=17;y<401;++y) for (int x=53;x<475;++x)
        pattern[y*side+x][0]=x<160 || y<83 ? 1.f : x>360 || y>315 ? .5f : 0.f;
    const Image custom{pattern.data(),side,side,side*16,Depth::F32};
    std::vector<Pixel> pixels(3840*2160);
    driver.call("cuMemAlloc_v2",&driver.output,pixels.size()*sizeof(Pixel));
    driver.call("cuMemAlloc_v2",&driver.input,pattern.size()*sizeof(Pixel));
    std::vector<Pixel> texels(pattern);
    for (auto& texel:texels) std::reverse(texel.begin(),texel.end());
    driver.call("cuMemcpyHtoD_v2",driver.input,texels.data(),texels.size()*sizeof(Pixel));
    const gpu::Surface texture{driver.input,side,side,side*16,0,0};
    driver.call("cuMemAlloc_v2",&driver.pyramid,gpu::scratchBytes(texture));
    std::cout << "scene,device,first_ms,median_ms,alpha_mean\n";
    for (const auto& scene:scenes) {
        Params p;
        p.mask=Mask::None;
        p.spacingX=p.spacingY=scene.pitch;
        p.size=scene.size;
        p.centerX=scene.w*.5+.37;
        p.centerY=scene.h*.5+.125;
        p.shape=scene.shape;
        if (p.shape==Shape::Star) {
            p.randomX=p.randomY=scene.pitch*.14;
            p.randomSize=.21; p.randomHue=37; p.randomAngle=58;
            p.gridAngle=17.5; p.opacity=.72; p.color={.17f,.73f,.95f};
            auto& e=p.effector;
            e.enabled=true; e.size=.48; e.rotation=107; e.x=scene.w*.5; e.y=scene.h*.5;
            e.diameter=scene.h*.6;
        }
        gpu::Work w{};
        const bool useGPU=gpu::prepare(w,p,1,1,scene.w,scene.h);
        if (p.shape==Shape::Custom) { w.custom=texture; w.pyramid=driver.pyramid; }
        w.dst={driver.output,scene.w,scene.h,scene.w*16,0,0};
        if (gpu::cacheBytes(w)) w.cache=driver.cache;
        const Output out{pixels.data(),scene.w,scene.h,scene.w*16,Depth::F32,0,0,AlphaMode::Straight};
        std::array<double,11> ms{};
        double cold=0;
        for (int i=-1;i<int(ms.size());++i) {
            const auto start=std::chrono::steady_clock::now();
            if (useGPU) check(gpu::render(driver.device,driver.context,nullptr,w)==gpu::Result::Ok,"Benchmark kernel");
            else check(render(p,{{},custom},out)==Status::Ok,"Benchmark CPU");
            const std::chrono::duration<double,std::milli> elapsed=std::chrono::steady_clock::now()-start;
            (i<0 ? cold : ms[i])=elapsed.count();
        }
        if (useGPU) driver.call("cuMemcpyDtoH_v2",pixels.data(),driver.output,size_t(scene.w)*scene.h*16);
        double alpha=0;
        for (int k=0;k<scene.w*scene.h;++k) alpha+=pixels[k][useGPU ? 3 : 0];
        alpha/=scene.w*scene.h;
        check(alpha>0 && alpha<=1,"Empty or invalid result");
        std::sort(ms.begin(),ms.end());
        std::cout << scene.name << ',' << (useGPU ? "CUDA" : "CPU") << ',' << cold << ','
                  << ms[ms.size()/2] << ',' << alpha << std::endl;
    }
}
} // namespace

int main(int argc,char** argv) {
    try {
        const std::string_view mode=argc>1 ? argv[1] : "";
        const bool cold=mode=="--cold" || mode=="--cold-ptx";
        // Private test process only. Leave disk caches and driver settings intact.
        if (cold) check(SetEnvironmentVariableW(L"CUDA_CACHE_DISABLE",L"1")!=0,"Disable test JIT cache");
        Driver driver;
        if (!driver.lib) return 77;
        initialize(driver,mode=="--ptx" || mode=="--cold-ptx",cold);
        if (cold) return 0;
        if (argc==2 && std::string_view(argv[1])=="--bench") benchmark(driver);
        else { exercise(driver); denseStars(driver); straight8(driver); stress(driver); }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
