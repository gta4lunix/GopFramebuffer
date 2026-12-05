// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "../NativeLegacyRequest.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    assert(native_legacy_single_layer_state(1,0,0));
    assert(native_legacy_single_layer_state(0x80000007U,0x80000006U,0xff000000U));
    // Exhaust the four-layer masks: exactly layer zero may remain active.
    for(uint32_t updated=0;updated<16;updated++)
        for(uint32_t disabled=0;disabled<16;disabled++) {
            int expected=!(disabled & ~updated) && (updated & ~disabled)==1;
            assert(native_legacy_single_layer_state(updated,disabled,0)==expected);
            assert(native_legacy_single_layer_state(updated|0x80000000U,
                disabled|0x80000000U,0xff000000U)==expected);
        }
    assert(!native_legacy_single_layer_state(0x80000001U,0,0xff000000U));
    assert(!native_legacy_single_layer_state(0x80000001U,0x80000000U,0xffff0000U));
    assert(!native_legacy_single_layer_state(1,0,0xff000000U));
    assert(!native_legacy_single_layer_state(0x101,0x100,0));
    assert(!native_legacy_single_layer_state(0x80000001U,0x80000000U,0));
    // Blank swaps: every updated layer disabled over black, nothing enabled.
    assert(native_legacy_blank_state(0x80000007U,0x80000007U,0xff000000U));
    assert(native_legacy_blank_state(0x80000000U,0x80000000U,0xff000000U));
    assert(native_legacy_blank_state(3,3,0));
    assert(!native_legacy_blank_state(0,0,0));
    assert(!native_legacy_blank_state(0x80000007U,0x80000006U,0xff000000U));
    assert(!native_legacy_blank_state(0x80000007U,0x80000007U,0));
    assert(!native_legacy_blank_state(3,3,0xff000000U));
    assert(!native_legacy_blank_state(0x80000007U,0x80000007U,0xffff0000U));
    assert(!native_legacy_blank_state(0x100,0x100,0));
    for(uint32_t updated=0;updated<16;updated++)
        for(uint32_t disabled=0;disabled<16;disabled++)
            assert(!native_legacy_blank_state(updated,disabled,0) || (updated && updated==disabled));
    {
        uint32_t frame[24];memset(frame,0xcc,sizeof(frame));
        assert(native_legacy_fill_pixels(frame,64,16,3,4,0xff000000U));
        for(unsigned row=0;row<4;++row) {
            for(unsigned column=0;column<3;++column)assert(frame[row*4+column]==0xff000000U);
            assert(frame[row*4+3]==0xcccccccc);
        }
        for(unsigned i=16;i<24;++i)assert(frame[i]==0xcccccccc);
        uint32_t before[24];memcpy(before,frame,sizeof(frame));
        assert(!native_legacy_fill_pixels((unsigned char *)frame+1,64,16,3,4,0));
        assert(!native_legacy_fill_pixels(frame,63,16,3,4,0));
        assert(!native_legacy_fill_pixels(frame,64,14,3,4,0));
        assert(!native_legacy_fill_pixels(frame,64,16,0,4,0));
        assert(!memcmp(before,frame,sizeof(frame)));
    }
    {
        unsigned char image[4*4*4];memset(image,0,sizeof(image));uint64_t scan[5];
        assert(native_legacy_frame_scan(image,sizeof(image),16,4,4,scan)&&!scan[0]&&scan[1]==UINT64_MAX&&scan[2]==UINT64_MAX&&!scan[3]&&!scan[4]);
        image[3]=0xff;image[3*16+2*4+3]=0xff; /* alpha alone is black */
        assert(native_legacy_frame_scan(image,sizeof(image),16,4,4,scan)&&!scan[0]);
        image[1*16+2*4+1]=1;image[3*16+0*4]=7;image[2*16+3*4+2]=9;
        assert(native_legacy_frame_scan(image,sizeof(image),16,4,4,scan)&&scan[0]==3&&scan[1]==0&&scan[2]==1&&scan[3]==3&&scan[4]==3);
        assert(!native_legacy_frame_scan(image,sizeof(image)-1,16,4,4,scan)&&!scan[0]);
        assert(!native_legacy_frame_scan(NULL,sizeof(image),16,4,4,scan));
    }
    {
        unsigned char image[4*4*4];uint32_t colors[4];uint64_t counts[4],other=99;
        for(unsigned i=0;i<4*4;++i){image[i*4]=1;image[i*4+1]=2;image[i*4+2]=3;image[i*4+3]=0xff;}
        assert(native_legacy_frame_colors(image,sizeof(image),16,4,4,colors,counts,&other)&&colors[0]==0xff030201U&&counts[0]==16&&!counts[1]&&!other);
        for(unsigned i=0;i<6;++i)image[i*4]=(unsigned char)(10+i); /* 6 distinct values + 10 original */
        assert(native_legacy_frame_colors(image,sizeof(image),16,4,4,colors,counts,&other));
        assert(counts[0]+counts[1]+counts[2]+counts[3]+other==16&&counts[0]==1&&counts[3]==1&&other==2+10);
        assert(!native_legacy_frame_colors(image,sizeof(image)-1,16,4,4,colors,counts,&other)&&!counts[0]&&!other);
    }
    {
        // Accepted-swap slots: fill all eight, keep each request in its own
        // slot, refuse a ninth without disturbing any pending entry, and
        // reuse the slot a retirement freed.
        const void *slots[8];memset(slots,0,sizeof(slots));
        for(unsigned i=0;i<8;++i) {
            const void *request=(const void *)(uintptr_t)(i+1);
            assert(native_legacy_validated_slot(slots,8,request)==(int)i);
            slots[i]=request;
        }
        for(unsigned i=0;i<8;++i) {
            const void *request=(const void *)(uintptr_t)(i+1);
            assert(native_legacy_validated_slot(slots,8,request)==(int)i);
            assert(slots[i]==request);
        }
        assert(native_legacy_validated_slot(slots,8,(const void *)(uintptr_t)9)==-1);
        for(unsigned i=0;i<8;++i)assert(slots[i]==(const void *)(uintptr_t)(i+1));
        slots[3]=0;
        assert(native_legacy_validated_slot(slots,8,(const void *)(uintptr_t)9)==3);
        assert(native_legacy_validated_slot(NULL,8,(const void *)(uintptr_t)1)==-1);
        assert(native_legacy_validated_slot(slots,0,(const void *)(uintptr_t)1)==-1);
        // A null request is never a slot owner.
        assert(native_legacy_validated_slot(slots,8,NULL)==-1);
    }
    {
        // Normal-NC copy/fill: 64-byte rows through non-volatile stores, a
        // padded destination stride, a 12-byte tail row and refusals.
        unsigned char src[2*80],dst[2*96];
        memset(src,0x11,sizeof(src));memset(dst,0xcc,sizeof(dst));
        for(unsigned i=0;i<64;++i){src[i]=(unsigned char)i;src[80+i]=(unsigned char)(i+64);}
        assert(native_legacy_copy_pixels_nc(dst,sizeof(dst),96,src,sizeof(src),80,16,2));
        for(unsigned row=0;row<2;++row){assert(!memcmp(dst+row*96,src+row*80,64));
            for(unsigned i=64;i<96;++i)assert(dst[row*96+i]==0xcc);}
        memset(dst,0xcc,sizeof(dst));
        assert(native_legacy_fill_pixels_nc(dst,sizeof(dst),96,16,2,0xaabbccddU));
        for(unsigned row=0;row<2;++row){const uint32_t *p=(const uint32_t *)(dst+row*96);
            for(unsigned c=0;c<16;++c)assert(p[c]==0xaabbccddU);
            for(unsigned i=64;i<96;++i)assert(dst[row*96+i]==0xcc);}
        unsigned char s3[3*16],d3[3*20];
        memset(s3,0x22,sizeof(s3));memset(d3,0xcc,sizeof(d3));
        for(unsigned i=0;i<12;++i){s3[i]=(unsigned char)(0x30+i);s3[16+i]=(unsigned char)(0x40+i);s3[32+i]=(unsigned char)(0x50+i);}
        assert(native_legacy_copy_pixels_nc(d3,sizeof(d3),20,s3,sizeof(s3),16,3,3));
        for(unsigned row=0;row<3;++row){assert(!memcmp(d3+row*20,s3+row*16,12));
            for(unsigned i=12;i<20;++i)assert(d3[row*20+i]==0xcc);}
        memset(d3,0xcc,sizeof(d3));
        assert(native_legacy_fill_pixels_nc(d3,sizeof(d3),20,3,3,0x11223344U));
        for(unsigned row=0;row<3;++row){const uint32_t *p=(const uint32_t *)(d3+row*20);
            for(unsigned c=0;c<3;++c)assert(p[c]==0x11223344U);
            for(unsigned i=12;i<20;++i)assert(d3[row*20+i]==0xcc);}
        assert(!native_legacy_copy_pixels_nc(NULL,sizeof(d3),20,s3,sizeof(s3),16,3,3));
        assert(!native_legacy_copy_pixels_nc(d3,sizeof(d3),21,s3,sizeof(s3),16,3,3));
        assert(!native_legacy_fill_pixels_nc(d3,sizeof(d3)-1,20,3,3,0));
    }
    {
        // Nearest-neighbour scaling: 5x3 -> 3x4 with a repeated source row,
        // padded destination stride, the 1:1 mapping and refusals.
        unsigned char src[3*20],dst[4*20];
        memset(src,0x11,sizeof(src));
        for(unsigned y=0;y<3;++y)for(unsigned x=0;x<5;++x){
            uint32_t v=0xaa000000U|(y<<8)|x;
            memcpy(src+y*20+x*4,&v,4);
        }
        memset(dst,0xcc,sizeof(dst));
        assert(native_legacy_copy_scaled(dst,sizeof(dst),20,src,sizeof(src),20,5,3,3,4));
        for(unsigned y=0;y<4;++y){
            const uint32_t *row=(const uint32_t *)(dst+y*20);
            unsigned sy=y*3/4;
            for(unsigned x=0;x<3;++x){
                unsigned sx=x*5/3;
                assert(row[x]==(0xaa000000U|(sy<<8)|sx));
            }
            for(unsigned i=12;i<20;++i)assert(dst[y*20+i]==0xcc);
        }
        unsigned char same[3*20];memset(same,0xcc,sizeof(same));
        assert(native_legacy_copy_scaled(same,sizeof(same),20,src,sizeof(src),20,5,3,5,3));
        for(unsigned y=0;y<3;++y)assert(!memcmp(same+y*20,src+y*20,20));
        assert(!native_legacy_copy_scaled(NULL,sizeof(dst),20,src,sizeof(src),20,5,3,3,4));
        assert(!native_legacy_copy_scaled(dst,sizeof(dst)-1,20,src,sizeof(src),20,5,3,3,4));
        assert(!native_legacy_copy_scaled(dst,sizeof(dst),21,src,sizeof(src),20,5,3,3,4));
        assert(!native_legacy_copy_scaled(dst,sizeof(dst),20,src,sizeof(src),20,0,3,3,4));
    }
    {
        // Refresh attributes: 60 Hz only when fixed; 15..240 otherwise.
        assert(native_legacy_refresh_attributes(60,1));
        assert(!native_legacy_refresh_attributes(60,0));
        assert(native_legacy_refresh_attributes(30,0));
        assert(native_legacy_refresh_attributes(120,0));
        assert(native_legacy_refresh_attributes(15,0));
        assert(native_legacy_refresh_attributes(240,0));
        assert(!native_legacy_refresh_attributes(14,1));
        assert(!native_legacy_refresh_attributes(241,1));
        assert(!native_legacy_refresh_attributes(0,1));
    }
    {
        // Packed request geometry: 816/820 are the destination dimensions
        // written by the original family, so the source canvas comes from
        // rect0. A 1536x2048 source must pass; this is the Zoom regression.
        unsigned char request[1288];
        NativeLegacySwapGeometry geometry;
        const struct {uint32_t sw,sh,dw,dh;int ok,native;} cases[]={
            {1200,2000,1200,2000,1,1},
            {1536,2048,1200,2000,1,0},
            {800,600,1200,2000,1,0},
            {2160,1620,1200,2000,1,0},
            {2048,1536,1200,2000,1,0},
            {0,2000,1200,2000,0,0},
            {1536,0,1200,2000,0,0},
            {16385,2048,1200,2000,0,0},
            {1536,2048,1199,2000,0,0},
        };
        for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
            uint32_t source[4]={0,0,cases[i].sw,cases[i].sh};
            uint32_t destination[4]={0,0,cases[i].dw,cases[i].dh};
            uint32_t destinationW=cases[i].dw,destinationH=cases[i].dh;
            memset(request,0,sizeof(request));
            memcpy(request+17,source,sizeof(source));
            memcpy(request+81,destination,sizeof(destination));
            memcpy(request+816,&destinationW,4);memcpy(request+820,&destinationH,4);
            memset(&geometry,0,sizeof(geometry));
            const int got=native_legacy_request_geometry(request,1200,2000,&geometry);
            assert(got==cases[i].ok);
            if(got){
                assert(geometry.sourceWidth==cases[i].sw && geometry.sourceHeight==cases[i].sh);
                assert(geometry.width==1200 && geometry.height==2000);
                assert(native_legacy_geometry_is_native(&geometry)==cases[i].native);
            }
        }
        uint32_t source[4]={1,0,1536,2048},destination[4]={0,0,1200,2000};
        memset(request,0,sizeof(request));
        memcpy(request+17,source,sizeof(source));memcpy(request+81,destination,sizeof(destination));
        assert(!native_legacy_request_geometry(request,1200,2000,&geometry));
        source[0]=0;source[1]=1;
        memcpy(request+17,source,sizeof(source));
        assert(!native_legacy_request_geometry(request,1200,2000,&geometry));
        assert(!native_legacy_request_geometry(NULL,1200,2000,&geometry));
        assert(!native_legacy_request_geometry(request,0,2000,&geometry));
        assert(!native_legacy_request_geometry(request,1200,2000,NULL));
    }
    {
        // The real Zoom geometry: 1536x2048 -> 1200x2000. Place markers at
        // the source pixel each probed destination samples and verify them.
        const uint32_t sourceW=1536,sourceH=2048,width=1200,height=2000;
        unsigned char *source=malloc((size_t)sourceW*sourceH*4);
        unsigned char *destination=malloc((size_t)width*height*4);
        assert(source && destination);
        memset(source,0x33,(size_t)sourceW*sourceH*4);
        memset(destination,0,(size_t)width*height*4);
        const struct {uint32_t x,y,value;} probes[]={
            {0,0,0xffff0001U},{width-1,0,0xff00ff02U},
            {0,height-1,0xffff0003U},{width-1,height-1,0x0000ff04U},
            {width/2,height/2,0x12345678U}};
        for(unsigned i=0;i<sizeof(probes)/sizeof(probes[0]);++i){
            const uint32_t sourceX=(uint32_t)(((uint64_t)probes[i].x*sourceW)/width);
            const uint32_t sourceY=(uint32_t)(((uint64_t)probes[i].y*sourceH)/height);
            memcpy(source+((size_t)sourceY*sourceW+sourceX)*4,&probes[i].value,4);
        }
        assert(native_legacy_copy_scaled(destination,(uint64_t)width*height*4,(uint64_t)width*4,
            source,(uint64_t)sourceW*sourceH*4,(uint64_t)sourceW*4,sourceW,sourceH,width,height));
        for(unsigned i=0;i<sizeof(probes)/sizeof(probes[0]);++i){
            uint32_t value=0;
            memcpy(&value,destination+((size_t)probes[i].y*width+probes[i].x)*4,4);
            assert(value==probes[i].value);
        }
        free(destination);free(source);
    }
    assert(native_legacy_surface_bounds(800,600,3328,1998848,1998848));
    assert(native_legacy_surface_bounds(800,600,3200,1920000,1920000));
    assert(!native_legacy_surface_bounds(800,600,3199,1920000,1920000));
    assert(!native_legacy_surface_bounds(800,600,3328,1996799,1998848));
    assert(!native_legacy_surface_bounds(800,600,3328,1998848,1998847));
    assert(!native_legacy_surface_bounds(800,600,UINT64_MAX,UINT64_MAX,UINT64_MAX));
    assert(!native_legacy_surface_bounds(0,600,3328,1998848,1998848));
    for(unsigned offset=0;offset<8;++offset) {
        unsigned char storage[80]; uint32_t target[20];
        for(unsigned i=0;i<sizeof(storage);++i)storage[i]=(unsigned char)(i+1);
        memset(target,0xcc,sizeof(target));
        assert(native_legacy_copy_pixels(target,60,20,storage+offset,51,17,3,3));
        const unsigned char *result=(const unsigned char *)target;
        for(unsigned row=0;row<3;++row) {
            assert(!memcmp(result+row*20,storage+offset+row*17,12));
            for(unsigned i=12;i<20;++i)assert(result[row*20+i]==0xcc);
        }
        for(unsigned i=60;i<sizeof(target);++i)assert(result[i]==0xcc);
        uint32_t before[20];memcpy(before,target,sizeof(target));
        assert(!native_legacy_copy_pixels((unsigned char *)target+1,60,20,storage,51,17,3,3));
        assert(!native_legacy_copy_pixels(target,63,21,storage,51,17,3,3));
        assert(!native_legacy_copy_pixels(target,60,20,storage,50,17,3,3));
        assert(!native_legacy_copy_pixels(target,59,20,storage,51,17,3,3));
        assert(!native_legacy_copy_pixels(target,60,20,(const void *)(UINTPTR_MAX-16),51,17,3,3));
        assert(!memcmp(before,target,sizeof(target)));
    }
    return 0;
}
