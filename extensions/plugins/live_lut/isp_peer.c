/* SPDX-License-Identifier: MIT */
#include "host_version.h"
#include "isp_peer.h"
#include "subject_af_peer.h"

static struct isp_peer *peer;
static uint32_t host_kind,generation;
static struct isp_peer_selection last;

int z72_isp_peer_connect(void)
{
    if (__atomic_load_n(&peer,__ATOMIC_ACQUIRE)) return 1;
    uint32_t kind=__atomic_load_n(&host_kind,__ATOMIC_ACQUIRE);
    if (!kind) {
        kind=z72_host_detect()==Z72_HOST_R5 ? 1u : 2u;
        __atomic_store_n(&host_kind,kind,__ATOMIC_RELEASE);
    }
    if (kind!=1u) return 0;
    const volatile struct z72_slave_peer_header *image=z72_slave_peer_image();
    if (!image) return 0;
    const volatile struct z72_isp_peer_directory *directory=(const void *)image;
    z72_slave_peer_invalidate(image,sizeof(*directory));
    const volatile struct z72_slave_peer_header *header=image;
    if (image->protocol==Z72_SUBJECT_AF_PEER_PROTOCOL &&
        directory->marker==ISP_PEER_DIRECTORY_MAGIC) header=&directory->isp;
    if (header->protocol!=ISP_PEER_PROTOCOL || header->version!=ISP_PEER_VERSION ||
        header->bytes!=sizeof(struct isp_peer)) return 0;
    struct isp_peer *candidate=z72_slave_peer_alias((uint32_t)header->mailbox,sizeof(*candidate));
    uint32_t offset=(uint32_t)candidate-(uint32_t)image;
    if (!candidate || offset<64u || offset>Z72_SLAVE_MAX_IMAGE-sizeof(*candidate)) return 0;
    const volatile struct isp_peer *remote=candidate;
    z72_slave_peer_invalidate(&remote->capture,sizeof(remote->capture));
    if (remote->capture.ready!=ISP_PEER_READY) return 0;
    __atomic_store_n(&peer,candidate,__ATOMIC_RELEASE);
    return 1;
}

static int same_style(const struct z72_style_fixed *a,const struct z72_style_fixed *b)
{
    const unsigned char *left=(const void *)a,*right=(const void *)b;
    for (uint32_t i=0;i<sizeof(*a);++i)
        if (left[i]!=right[i]) return 0;
    return 1;
}

int z72_isp_peer_set(const struct z72_style_fixed *style,enum z72_style_chroma_mode chroma,int limit_paired)
{
    if (!z72_isp_peer_connect()) return 0;
    uint32_t enabled=style!=0, limit=limit_paired!=0;
    if (enabled==last.enabled && (!enabled ||
        (last.chroma==(uint32_t)chroma && last.limit_paired==limit && same_style(&last.style,style)))) return 1;
    if (style && ((uint32_t)chroma>Z72_STYLE_LUT_BASE || !z72_style_valid(style))) return 0;

    uint32_t next=generation+1u;
    if (!next) next=2u; /* Zero is the initial OFF generation. */
    struct isp_peer_selection *destination=&peer->selection[next&1u];
    last.enabled=enabled;
    last.chroma=(uint32_t)chroma;
    last.limit_paired=limit;
    if (style) z72_style_copy(&last.style,style,sizeof(last.style));
    z72_style_copy(destination,&last,sizeof(last));
    z72_slave_peer_clean(destination,sizeof(*destination));
    __atomic_store_n(&peer->generation,next,__ATOMIC_RELEASE);
    z72_slave_peer_clean(&peer->generation,sizeof(peer->generation));
    generation=next;
    return 1;
}

void z72_isp_peer_read_stats(struct z72_isp_capture_stats *stats)
{
    static const struct z72_isp_capture_stats empty;
    const volatile struct z72_isp_capture_stats *source=&empty;
    const volatile struct isp_peer *remote=__atomic_load_n(&peer,__ATOMIC_ACQUIRE);
    if (remote) {
        z72_slave_peer_invalidate(&remote->capture,sizeof(remote->capture));
        source=&remote->capture.stats;
    }
    for (uint32_t bank=0;bank<2u;++bank) {
        stats->applied[bank]=source->applied[bank];
        stats->restored[bank]=source->restored[bank];
        stats->deferred[bank]=source->deferred[bank];
    }
}
