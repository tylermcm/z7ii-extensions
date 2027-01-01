/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "host_version.h"
#include "version.h"

typedef z72_u32 u32;
enum { TITLE, VERSION, HOST, PROJECT, WEBSITE, TARGET, LABEL_COUNT };
enum { CONTROL_EVENTS=13, BACK_EVENT=29, LATIN_STYLE=4 };

/* The native battery-information screen has fixed text and one invisible
 * navigation row. The extension owns its copy until power-off. */
static const u32 *const battery_header=(const u32 *)0xb18553acu;
static struct {
    u32 header[6],text[LABEL_COUNT+2][8],row[7],map[1];
    u32 events[CONTROL_EVENTS+2][4],callbacks[5];
} page;
static z72_open_setup_choice open_page;
static const unsigned short *host_label;

static int prepare(void)
{
    if (battery_header[0]!=8 || battery_header[1]!=0x1187c340u ||
        battery_header[2]!=0x117c4b88u || battery_header[3]!=0x117d7aa0u ||
        battery_header[4]!=0x118117f0u || battery_header[5]!=0x10001u) return 0;
    host_label=z72_host_version_label();
    return 1;
}

static const unsigned short *label(u32 language,u32 offset)
{
    (void)language;
    static const unsigned short *const lines[LABEL_COUNT]={
        [VERSION]=u"" Z72_MODULE_VERSION, [PROJECT]=u"Z7II Extensions",
        [WEBSITE]=u"github.com/JKWTCN/z7ii-extensions", [TARGET]=u"Nikon Z 7II C 1.70"
    };
    return offset==HOST ? host_label : lines[offset];
}

static struct z72_menu_page bind_page(u32 first,z72_open_setup_choice opener)
{
    const u32 (*text)[8]=(const u32 (*)[8])battery_header[2];
    const u32 (*events)[4]=(const u32 (*)[4])*(const u32 *)battery_header[4];
    void *(*copy)(void *,const void *,u32)=(void *)0x10360facu;
    static const unsigned char source_lines[]={0,1,8,2,3,7};
    copy(page.header,battery_header,sizeof(page.header));
    page.header[2]=(u32)page.text;
    page.header[3]=(u32)page.row;
    page.header[4]=(u32)page.map;
    for (u32 i=0;i<LABEL_COUNT;++i) {
        copy(page.text[i],text[source_lines[i]],sizeof(page.text[i]));
        page.text[i][0]=first+i;
        if (i!=TITLE) {
            u32 top=0x76u+(i-1)*0x34u;
            page.text[i][2]=text[1][2];
            page.text[i][4]=(top<<16)|0x004eu;
            page.text[i][5]=((top+0x28u)<<16)|0x02b8u;
        }
    }
    /* Back icon and terminator from the stock Airplane mode page. */
    copy(page.text[LABEL_COUNT],(const u32 *)0x117ccfe8u+8,2*sizeof(page.text[0]));
    copy(page.row,(const void *)battery_header[3],sizeof(page.row));
    page.row[1]=page.row[2]=0xffffu;
    page.row[6]=0x2ed0u;
    copy(page.events,events,CONTROL_EVENTS*sizeof(*events));
    copy(page.events[CONTROL_EVENTS],events[BACK_EVENT],2*sizeof(*events));
    page.map[0]=(u32)page.events;
    page.callbacks[2]=((const u32 *)0x10969804u)[2];
    open_page=opener;
    return (struct z72_menu_page){page.header,page.callbacks};
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(page.header,page.callbacks);
}

static u32 status(void) { return 0xd7u; }
static const unsigned char styles[LABEL_COUNT]={0,LATIN_STYLE,LATIN_STYLE,LATIN_STYLE,LATIN_STYLE,LATIN_STYLE};
static const struct z72_feature_setup setup={
    .group=Z72_SETUP_BOTTOM_GROUP,
    .labels={u"Custom firmware version",u"自定义固件版本",u"自訂韌體版本",u"사용자 펌웨어 버전"},
    .label_styles=styles,.label_count=LABEL_COUNT,.label=label,
    .open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Show the installed host version\nand the version of the extensions\nloaded from the memory card.",
        u"查看已安装的宿主固件版本和从存\n储卡加载的扩展模块版本。",
        u"查看已安裝的宿主韌體版本和從記\n憶卡載入的擴充模組版本。",
    }
};
__attribute__((visibility("hidden"))) const struct z72_feature z72_firmware_info={
    .prepare_hooks=prepare,.setup=&setup
};
