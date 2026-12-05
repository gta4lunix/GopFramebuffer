// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>
// Original SwapSetLayer sets the update bit and clears the disable bit for
// a nonnull surface; a null surface sets both. SwapSetBackgroundColor sets
// bit 31 in both masks and writes opaque RGB. These are masks, not counts.
// This backend only copies one complete premultiplied BGRA layer over black.
// Other layers, unknown bits and nonblack backgrounds require composition.
static inline int native_legacy_single_layer_state(uint32_t updated,
    uint32_t disabled, uint32_t background) {
    const uint32_t known = 0x8000000fU;
    if (((updated | disabled) & ~known) || (disabled & ~updated) ||
        (updated & ~disabled) != 1U) return 0;
    if (updated & 0x80000000U)
        return (disabled & 0x80000000U) && background == 0xff000000U;
    return background == 0;
}

// A swap that disables every updated layer over the black background asks the
// display to show nothing. It carries no surface; presenting it is a solid fill,
// not composition. Bit 31 is the background pseudo-layer, as above.
static inline int native_legacy_blank_state(uint32_t updated,
    uint32_t disabled, uint32_t background) {
    const uint32_t known = 0x8000000fU;
    if (((updated | disabled) & ~known) || !updated || updated != disabled) return 0;
    if (updated & 0x80000000U) return background == 0xff000000U;
    return background == 0;
}

// The family's generic slot 301 reports the 24..60 Hz range. Publish the
// requested rate for 15..240 Hz; 60 Hz only when the caller asks for the
// fixed rate, because the generic 1/60 is already correct without it.
static inline int native_legacy_refresh_attributes(unsigned hz,unsigned fixed) {
    return hz>=15 && hz<=240 && (hz!=60 || fixed==1);
}

// Packed original swap-request geometry. Offsets 17 and 81 are the source and
// destination full-frame rectangles; 816/820 are written by the original
// family from the display dimensions (NativeLegacyDisplay+5808/+5812), so they
// describe the destination, never the source canvas. The source size comes
// from rect0, which is why Display Zoom (for example 1536x2048 -> 1200x2000)
// must not be compared against 816/820. Every source geometry up to 16384 per
// axis is accepted; the only destination is the GOP display.
typedef struct NativeLegacySwapGeometry {
    uint32_t sourceWidth,sourceHeight,width,height;
} NativeLegacySwapGeometry;
static inline int native_legacy_request_geometry(const unsigned char *request,
    uint32_t width,uint32_t height,NativeLegacySwapGeometry *geometry) {
    if (!request || !geometry || !width || !height || width>16384 || height>16384)
        return 0;
    uint32_t source[4]={},destination[4]={};
    __builtin_memcpy(source,request+17,sizeof(source));
    __builtin_memcpy(destination,request+81,sizeof(destination));
    if (source[0] || source[1] || !source[2] || !source[3] ||
        source[2]>16384 || source[3]>16384) return 0;
    if (destination[0] || destination[1] ||
        destination[2]!=width || destination[3]!=height) return 0;
    geometry->sourceWidth=source[2];geometry->sourceHeight=source[3];
    geometry->width=width;geometry->height=height;
    return 1;
}
static inline int native_legacy_geometry_is_native(
    const NativeLegacySwapGeometry *geometry) {
    return geometry && geometry->sourceWidth==geometry->width &&
           geometry->sourceHeight==geometry->height;
}

// Accepted swaps wait in a small fixed table until the family retires them.
// A request already in the table keeps its slot; a new one takes the first
// free slot; a table with every slot pending refuses the new request (-1).
// Never evict a pending request: the queue would no longer recognise its own
// head and stop advancing, wedging every later swap.
static inline int native_legacy_validated_slot(const void *const *slots,
    unsigned count, const void *request) {
    if (!slots || !count || !request) return -1;
    for (unsigned i = 0; i < count; ++i) if (slots[i] == request) return (int)i;
    for (unsigned i = 0; i < count; ++i) if (!slots[i]) return (int)i;
    return -1;
}

// IOSurface rows and allocation have independent alignment. Copy visible
// pixels only, after bounding every row in the real memory descriptor.
static inline int native_legacy_surface_bounds(uint32_t width,uint32_t height,
    uint64_t stride,uint64_t allocation,uint64_t descriptorBytes) {
    if (!width || !height || width>16384 || height>16384 ||
        stride<(uint64_t)width*4 || stride>UINT64_MAX/height) return 0;
    return allocation>=stride*height && descriptorBytes>=allocation;
}

// The GOP destination is device memory: use aligned scalar pixel stores,
// never a general memcpy that may issue unaligned or wider device accesses.
// The source is normal mapped IOSurface memory and may have padded rows.
static inline int native_legacy_copy_layout(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, const void *source,
    uint64_t sourceBytes, uint64_t sourceStride, uint32_t width, uint32_t height) {
    uintptr_t dst=(uintptr_t)destination, src=(uintptr_t)source;
    if (!dst || !src || (dst&3) || (destinationStride&3) ||
        !native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes) ||
        !native_legacy_surface_bounds(width,height,sourceStride,sourceBytes,sourceBytes) ||
        destinationBytes>UINTPTR_MAX || sourceBytes>UINTPTR_MAX ||
        dst>UINTPTR_MAX-destinationBytes || src>UINTPTR_MAX-sourceBytes) return 0;
    return 1;
}
static inline int native_legacy_fill_pixels(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride,
    uint32_t width, uint32_t height, uint32_t value) {
    uintptr_t dst=(uintptr_t)destination;
    if (!dst || (dst&3) || (destinationStride&3) ||
        !native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes) ||
        destinationBytes>UINTPTR_MAX || dst>UINTPTR_MAX-destinationBytes) return 0;
    for (uint32_t row=0;row<height;++row) {
        volatile uint32_t *out=(volatile uint32_t *)(dst+row*destinationStride);
        for (uint32_t column=0;column<width;++column)out[column]=value;
    }
    return 1;
}
// Diagnostic reasons for the exact clauses of the two scanout helpers. The
// helpers remain the authority; these functions run only after a helper has
// refused a request, and the host test checks them against the helpers over
// every clause. One bit per clause so the panic line can name the rejection.
enum {
    kNativeLegacyCopyDstNull=1u<<0,
    kNativeLegacyCopySrcNull=1u<<1,
    kNativeLegacyCopyDstAlign=1u<<2,
    kNativeLegacyCopyDstStrideAlign=1u<<3,
    kNativeLegacyCopyDstBounds=1u<<4,
    kNativeLegacyCopySrcBounds=1u<<5,
    kNativeLegacyCopyDstBytes=1u<<6,
    kNativeLegacyCopySrcBytes=1u<<7,
    kNativeLegacyCopyDstWrap=1u<<8,
    kNativeLegacyCopySrcWrap=1u<<9,
};
static inline unsigned native_legacy_copy_reason(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, const void *source,
    uint64_t sourceBytes, uint64_t sourceStride, uint32_t width, uint32_t height) {
    uintptr_t dst=(uintptr_t)destination, src=(uintptr_t)source;unsigned reason=0;
    if (!dst) reason|=kNativeLegacyCopyDstNull;
    if (!src) reason|=kNativeLegacyCopySrcNull;
    if (dst&3) reason|=kNativeLegacyCopyDstAlign;
    if (destinationStride&3) reason|=kNativeLegacyCopyDstStrideAlign;
    if (!native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes)) reason|=kNativeLegacyCopyDstBounds;
    if (!native_legacy_surface_bounds(width,height,sourceStride,sourceBytes,sourceBytes)) reason|=kNativeLegacyCopySrcBounds;
    if (destinationBytes>UINTPTR_MAX) reason|=kNativeLegacyCopyDstBytes;
    if (sourceBytes>UINTPTR_MAX) reason|=kNativeLegacyCopySrcBytes;
    if (dst>UINTPTR_MAX-destinationBytes) reason|=kNativeLegacyCopyDstWrap;
    if (src>UINTPTR_MAX-sourceBytes) reason|=kNativeLegacyCopySrcWrap;
    return reason;
}
static inline unsigned native_legacy_fill_reason(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, uint32_t width, uint32_t height) {
    uintptr_t dst=(uintptr_t)destination;unsigned reason=0;
    if (!dst) reason|=kNativeLegacyCopyDstNull;
    if (dst&3) reason|=kNativeLegacyCopyDstAlign;
    if (destinationStride&3) reason|=kNativeLegacyCopyDstStrideAlign;
    if (!native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes)) reason|=kNativeLegacyCopyDstBounds;
    if (destinationBytes>UINTPTR_MAX) reason|=kNativeLegacyCopyDstBytes;
    if (dst>UINTPTR_MAX-destinationBytes) reason|=kNativeLegacyCopyDstWrap;
    return reason;
}
// Observation only: count pixels whose color channels are not all zero and their bounding box, so
// hardware photographs can tell an empty compositor frame from a display-path loss. out = count, minx,
// miny, maxx, maxy (min fields are UINT64_MAX and max fields 0 when every pixel is black).
static inline int native_legacy_frame_scan(const void *source, uint64_t sourceBytes,
    uint64_t sourceStride, uint32_t width, uint32_t height, uint64_t out[5]) {
    out[0]=0;out[1]=UINT64_MAX;out[2]=UINT64_MAX;out[3]=0;out[4]=0;
    uintptr_t src=(uintptr_t)source;
    if (!src || !native_legacy_surface_bounds(width,height,sourceStride,sourceBytes,sourceBytes) ||
        sourceBytes>UINTPTR_MAX || src>UINTPTR_MAX-sourceBytes) return 0;
    for (uint32_t row=0;row<height;++row) {
        const unsigned char *in=(const unsigned char *)(src+row*sourceStride);
        for (uint32_t column=0;column<width;++column) {
            const unsigned char *pixel=in+(uint64_t)column*4;
            if (pixel[0]|pixel[1]|pixel[2]) {
                ++out[0];
                if (column<out[1]) out[1]=column;
                if (row<out[2]) out[2]=row;
                if (column>out[3]) out[3]=column;
                if (row>out[4]) out[4]=row;
            }
        }
    }
    return 1;
}
// Observation only: first-fit table of the first four distinct pixel values (with alpha) and their
// counts; every further distinct value is counted in *other.
static inline int native_legacy_frame_colors(const void *source, uint64_t sourceBytes,
    uint64_t sourceStride, uint32_t width, uint32_t height,
    uint32_t colors[4], uint64_t counts[4], uint64_t *other) {
    for (unsigned i=0;i<4;++i){colors[i]=0;counts[i]=0;}
    *other=0;
    uintptr_t src=(uintptr_t)source;
    if (!src || !native_legacy_surface_bounds(width,height,sourceStride,sourceBytes,sourceBytes) ||
        sourceBytes>UINTPTR_MAX || src>UINTPTR_MAX-sourceBytes) return 0;
    unsigned used=0;
    for (uint32_t row=0;row<height;++row) {
        const unsigned char *in=(const unsigned char *)(src+row*sourceStride);
        for (uint32_t column=0;column<width;++column) {
            const unsigned char *pixel=in+(uint64_t)column*4;
            uint32_t value=(uint32_t)pixel[0] | ((uint32_t)pixel[1]<<8) | ((uint32_t)pixel[2]<<16) | ((uint32_t)pixel[3]<<24);
            unsigned i=0;
            while (i<used && colors[i]!=value) ++i;
            if (i<used) ++counts[i];
            else if (used<4) {colors[used]=value;counts[used]=1;++used;}
            else ++*other;
        }
    }
    return 1;
}
static inline int native_legacy_copy_pixels(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, const void *source,
    uint64_t sourceBytes, uint64_t sourceStride, uint32_t width, uint32_t height) {
    if (!native_legacy_copy_layout(destination,destinationBytes,destinationStride,
        source,sourceBytes,sourceStride,width,height)) return 0;
    uintptr_t dst=(uintptr_t)destination, src=(uintptr_t)source;
    // Source and destination are both BGRA8888 little-endian words, so the pixels move unchanged. Use aligned 64-bit
    // device stores (four per iteration) instead of byte-wise pixel assembly: the stores into device memory dominate.
    // The destination base and stride are 8-byte aligned in practice (checked here); otherwise 32-bit stores remain.
    int wide=!(dst&7) && !(destinationStride&7);
    for (uint32_t row=0;row<height;++row) {
        volatile uint32_t *out=(volatile uint32_t *)(dst+row*destinationStride);
        const unsigned char *in=(const unsigned char *)(src+row*sourceStride);
        uint32_t column=0;
        if (wide) {
            volatile uint64_t *out64=(volatile uint64_t *)out;
            for (;column+8<=width;column+=8) {
                uint64_t a,b,c,d;
                __builtin_memcpy(&a,in+(uint64_t)column*4,8);__builtin_memcpy(&b,in+(uint64_t)column*4+8,8);
                __builtin_memcpy(&c,in+(uint64_t)column*4+16,8);__builtin_memcpy(&d,in+(uint64_t)column*4+24,8);
                out64[column/2]=a;out64[column/2+1]=b;out64[column/2+2]=c;out64[column/2+3]=d;
            }
        }
        for (;column<width;++column) {
            uint32_t value;
            __builtin_memcpy(&value,in+(uint64_t)column*4,4);
            out[column]=value;
        }
    }
    return 1;
}

// Normal-NC scanout (kIOMapWriteCombineCache) removes the device-memory
// alignment rules, so whole 64-byte blocks can move through general-purpose
// registers. Explicit ldp/stp keep this path free of FP/SIMD registers; the
// caller still issues one dsb after the frame. The volatile path above
// remains the fallback for an inhibit-cache mapping.
#if defined(__aarch64__)
static inline void native_legacy_copy64(void *destination,const void *source) {
    __asm__ volatile(
        "ldp x9, x10, [%0]\n\t"
        "ldp x11, x12, [%0, #16]\n\t"
        "ldp x13, x14, [%0, #32]\n\t"
        "ldp x15, x16, [%0, #48]\n\t"
        "stp x9, x10, [%1]\n\t"
        "stp x11, x12, [%1, #16]\n\t"
        "stp x13, x14, [%1, #32]\n\t"
        "stp x15, x16, [%1, #48]"
        :: "r"(source), "r"(destination)
        : "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "memory");
}
static inline void native_legacy_fill64(void *destination,uint64_t pattern) {
    __asm__ volatile(
        "mov x9, %0\n\t"
        "mov x10, %0\n\t"
        "stp x9, x10, [%1]\n\t"
        "stp x9, x10, [%1, #16]\n\t"
        "stp x9, x10, [%1, #32]\n\t"
        "stp x9, x10, [%1, #48]"
        :: "r"(pattern), "r"(destination)
        : "x9", "x10", "memory");
}
#else
static inline void native_legacy_copy64(void *destination,const void *source) {
    __builtin_memcpy(destination,source,64);
}
static inline void native_legacy_fill64(void *destination,uint64_t pattern) {
    uint64_t block[8];
    for (unsigned i=0;i<8;++i)block[i]=pattern;
    __builtin_memcpy(destination,block,64);
}
#endif
static inline int native_legacy_copy_pixels_nc(void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, const void *source,
    uint64_t sourceBytes, uint64_t sourceStride, uint32_t width, uint32_t height) {
    if (!native_legacy_copy_layout((volatile void *)destination,
        destinationBytes,destinationStride,source,sourceBytes,sourceStride,
        width,height)) return 0;
    uintptr_t dst=(uintptr_t)destination, src=(uintptr_t)source;
    const int wide=!(dst&7) && !(destinationStride&7) && !(src&7) && !(sourceStride&7);
    for (uint32_t row=0;row<height;++row) {
        unsigned char *out=(unsigned char *)(dst+(uint64_t)row*destinationStride);
        const unsigned char *in=(const unsigned char *)(src+(uint64_t)row*sourceStride);
        uint32_t bytes=width*4,at=0;
        if (wide) {
            for (;at+64<=bytes;at+=64)native_legacy_copy64(out+at,in+at);
        }
        // Volatile 32-bit tail: never let the compiler vectorise it into
        // FP/SIMD registers (the kernel path is GPR-only).
        for (;at<bytes;at+=4) {
            uint32_t value;
            __builtin_memcpy(&value,in+at,4);
            *(volatile uint32_t *)(out+at)=value;
        }
    }
    return 1;
}
static inline int native_legacy_fill_pixels_nc(void *destination,
    uint64_t destinationBytes, uint64_t destinationStride,
    uint32_t width, uint32_t height, uint32_t value) {
    uintptr_t dst=(uintptr_t)destination;
    if (!dst || (dst&3) || (destinationStride&3) ||
        !native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes) ||
        destinationBytes>UINTPTR_MAX || dst>UINTPTR_MAX-destinationBytes) return 0;
    const int wide=!(dst&7) && !(destinationStride&7);
    const uint64_t pattern=((uint64_t)value<<32)|value;
    for (uint32_t row=0;row<height;++row) {
        unsigned char *out=(unsigned char *)(dst+(uint64_t)row*destinationStride);
        uint32_t bytes=width*4,at=0;
        if (wide) {
            for (;at+64<=bytes;at+=64)native_legacy_fill64(out+at,pattern);
        }
        volatile uint32_t *tail=(volatile uint32_t *)(out+at);
        for (;at<bytes;at+=4)*tail++=value;
    }
    return 1;
}

// Full-frame nearest-neighbour scaling for Display Zoom (for example
// 1536x2048 -> 1200x2000). The source canvas and the destination display are
// bounded independently; a repeated source row reuses the previous output
// row instead of scaling it again. Scalar 32-bit accesses keep it safe for
// both scanout mappings and free of FP/SIMD registers.
static inline int native_legacy_scaled_layout(void *destination,
    uint64_t destinationBytes,uint64_t destinationStride,const void *source,
    uint64_t sourceBytes,uint64_t sourceStride,uint32_t sourceWidth,
    uint32_t sourceHeight,uint32_t width,uint32_t height) {
    uintptr_t dst=(uintptr_t)destination,src=(uintptr_t)source;
    if (!dst || !src || (dst&3) || (destinationStride&3) || (sourceStride&3) ||
        !native_legacy_surface_bounds(width,height,destinationStride,destinationBytes,destinationBytes) ||
        !native_legacy_surface_bounds(sourceWidth,sourceHeight,sourceStride,sourceBytes,sourceBytes) ||
        destinationBytes>UINTPTR_MAX || sourceBytes>UINTPTR_MAX ||
        dst>UINTPTR_MAX-destinationBytes || src>UINTPTR_MAX-sourceBytes) return 0;
    return 1;
}
static inline int native_legacy_copy_scaled(void *destination,
    uint64_t destinationBytes,uint64_t destinationStride,const void *source,
    uint64_t sourceBytes,uint64_t sourceStride,uint32_t sourceWidth,
    uint32_t sourceHeight,uint32_t width,uint32_t height) {
    if (!native_legacy_scaled_layout(destination,destinationBytes,destinationStride,
        source,sourceBytes,sourceStride,sourceWidth,sourceHeight,width,height)) return 0;
    uintptr_t dst=(uintptr_t)destination,src=(uintptr_t)source;
    uint32_t previousSourceRow=UINT32_MAX;
    uintptr_t previousDestinationRow=0;
    for (uint32_t y=0;y<height;++y) {
        const uint32_t sourceY=(uint32_t)(((uint64_t)y*sourceHeight)/height);
        unsigned char *out=(unsigned char *)(dst+(uint64_t)y*destinationStride);
        if (sourceY==previousSourceRow && previousDestinationRow) {
            const volatile uint32_t *previous=(const volatile uint32_t *)previousDestinationRow;
            volatile uint32_t *target=(volatile uint32_t *)out;
            for (uint32_t x=0;x<width;++x)target[x]=previous[x];
        } else {
            const unsigned char *in=(const unsigned char *)(src+(uint64_t)sourceY*sourceStride);
            volatile uint32_t *target=(volatile uint32_t *)out;
            for (uint32_t x=0;x<width;++x) {
                const uint32_t sourceX=(uint32_t)(((uint64_t)x*sourceWidth)/width);
                uint32_t value;
                __builtin_memcpy(&value,in+(uint64_t)sourceX*4,4);
                target[x]=value;
            }
        }
        previousSourceRow=sourceY;previousDestinationRow=(uintptr_t)out;
    }
    return 1;
}

// Differential copy for the slow scanout memory: only 64-byte blocks that differ from the previous frame (kept in an ordinary
// cached shadow buffer, rows packed at width*4) are stored to the device mapping. The shadow must start from a full copy
// (valid=0 copies everything). Returns the number of bytes stored, or UINT64_MAX when the geometry needs the plain copy.
static inline uint64_t native_legacy_copy_diff(volatile void *destination,
    uint64_t destinationBytes, uint64_t destinationStride, const void *source,
    uint64_t sourceBytes, uint64_t sourceStride, uint32_t width, uint32_t height,
    void *shadow, int valid) {
    if (!native_legacy_copy_layout(destination,destinationBytes,destinationStride,
        source,sourceBytes,sourceStride,width,height)) return UINT64_MAX;
    uintptr_t dst=(uintptr_t)destination, src=(uintptr_t)source;
    if (!shadow || ((uintptr_t)shadow&7) || (dst&7) || (destinationStride&7) || (width&1)) return UINT64_MAX;
    uint64_t stored=0;
    const uint32_t words=width/2;
    for (uint32_t row=0;row<height;++row) {
        volatile uint64_t *out=(volatile uint64_t *)(dst+row*destinationStride);
        const unsigned char *in=(const unsigned char *)(src+row*sourceStride);
        uint64_t *old=(uint64_t *)((unsigned char *)shadow+(uint64_t)row*width*4);
        uint32_t w=0;
        for (;w+8<=words;w+=8) {
            uint64_t v[8];
            __builtin_memcpy(v,in+(uint64_t)w*8,64);
            if (valid && !((v[0]^old[w])|(v[1]^old[w+1])|(v[2]^old[w+2])|(v[3]^old[w+3])|
                           (v[4]^old[w+4])|(v[5]^old[w+5])|(v[6]^old[w+6])|(v[7]^old[w+7]))) continue;
            for (unsigned i=0;i<8;++i){out[w+i]=v[i];old[w+i]=v[i];}
            stored+=64;
        }
        for (;w<words;++w) {
            uint64_t v;
            __builtin_memcpy(&v,in+(uint64_t)w*8,8);
            if (valid && v==old[w]) continue;
            out[w]=v;old[w]=v;stored+=8;
        }
    }
    return stored;
}
