#include "formats/anm_projection.hpp"
#include <cstdio>

int main()
{
    using th95::format::projectAnmQuad;
    const th95::format::AnmViewport field{128,16,384,448};
    int failures=0;
    const auto near=[&](float actual,float expected,const char *label){
        if(std::isfinite(actual)&&std::fabs(actual-expected)<.001f)return;
        std::fprintf(stderr,"%s: expected %.9g, got %.9g\n",label,expected,actual);
        ++failures;
    };
    const auto flat=projectAnmQuad({{320,240,0}},{{128,256}},{{0,0,0}},{{0,0}},field);
    if(!flat)return 1;
    near((*flat)[0][0],256,"flat left");
    near((*flat)[0][1],112,"flat top");
    near((*flat)[3][0],384,"flat right");
    near((*flat)[3][1],368,"flat bottom");

    for(float angle:{0.0f,.6325128f,2.6011734f,-2.0f}){
        const auto left=projectAnmQuad({{235.420166f,156.3479f,0}},{{46.079994f,92.159988f}},
            {{0,1.795195818f,angle}},{{2,0}},field);
        const auto right=projectAnmQuad({{235.420166f,156.3479f,0}},{{46.079994f,92.159988f}},
            {{0,1.795195818f,angle}},{{1,0}},field);
        if(!left||!right)return 1;
        near((*left)[1][0],(*right)[0][0],"upper seam x");
        near((*left)[1][1],(*right)[0][1],"upper seam y");
        near((*left)[3][0],(*right)[2][0],"lower seam x");
        near((*left)[3][1],(*right)[2][1],"lower seam y");
    }

    const auto tilted=projectAnmQuad({{320,240,0}},{{256,256}},{{0,1.795195818f,0}},{{0,0}},field);
    if(!tilted)return 1;
    const float width=std::fabs((*tilted)[1][0]-(*tilted)[0][0]);
    const float height=std::fabs((*tilted)[2][1]-(*tilted)[0][1]);
    if(width>=height*.3f){std::fputs("Y rotation must foreshorten the ring\n",stderr);++failures;}
    if(std::fabs((*tilted)[0][1]-(*tilted)[1][1])<1){
        std::fputs("tilted corners must use perspective, not a flat cosine scale\n",stderr);++failures;
    }

    const auto mirrored=projectAnmQuad({{320,240,0}},{{-128,256}},{{0,0,0}},{{0,0}},field);
    if(!mirrored)return 1;
    near((*mirrored)[0][0],384,"negative scale left");
    near((*mirrored)[1][0],256,"negative scale right");
    if(projectAnmQuad({{320,240,2000}},{{128,128}},{{0,0,0}},{{0,0}},field)){
        std::fputs("quad behind the camera must not render\n",stderr);++failures;
    }
    return failures?1:0;
}
