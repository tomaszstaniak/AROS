/* Copyright (C) 2026, The AROS Development Team. All rights reserved.
 * The client's counters as a telemetry object, read-only. See
 * virgl_telemetry.h. The entries keep their order; new ones are only ever
 * added at the end, and "Counter set" says which list a reader got. */
#include <aros/debug.h>
#include <aros/asmcall.h>
#include <dos/dos.h>
#include <hidd/hidd.h>
#include <hidd/telemetry.h>
#include <hidd/system.h>
#include <oop/oop.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <proto/dos.h>
#include "virgl_intern.h"
#include "virgl_stats.h"
#include "virgl_telemetry.h"

struct avgl_counters avgl_counters;

/* Attribute bases of this file, obtained when the object is created */
static OOP_AttrBase telHiddAB, telTelemetryAB;
#undef HiddAttrBase
#define HiddAttrBase telHiddAB
#undef HiddTelemetryAB
#define HiddTelemetryAB telTelemetryAB

static struct virglstaticdata *tel_sd;
static ULONG started;               /* minutes since 1 January 1978 */

enum
{
    E_SET, E_STARTED, E_CONTEXTS, E_RESOURCES, E_COMMANDS, E_SUBMITS, E_UP_KB, E_DOWN_KB,
    E_PRESENTS, E_WAITS, E_STOPS, E_LATE, E_OPEN_FAIL, E_FALLBACKS, E_REL_CONTEXTS,
    E_REL_RESOURCES, E_REL_KB, E_COUNT
};
static const char *const entry_names[E_COUNT] =
{
    "Counter set", "Driver started", "Live contexts", "Live resources", "Commands", "Submits",
    "Uploaded KB", "Downloaded KB", "Presents", "Host waits over 3 s", "Host stops", "Late replies",
    "Open failures", "Software fallbacks", "Released contexts", "Released resources", "Released KB"
};

static LONG entry_value(ULONG e)
{
    ULONG count = 0;
    UQUAD bytes = 0;
    switch (e)
    {
    case E_SET: return 1;
    case E_STARTED: return (LONG)started;
    case E_CONTEXTS: return (LONG)avgl_counters.contexts_live;
    case E_RESOURCES: return (LONG)avgl_counters.resources_live;
    case E_COMMANDS: avgl_stat_total(AVGL_ST_COMMAND, &count, &bytes); return (LONG)count;
    case E_SUBMITS: avgl_stat_total(AVGL_ST_SUBMIT, &count, &bytes); return (LONG)count;
    case E_UP_KB: avgl_stat_total(AVGL_ST_PUT, &count, &bytes); return (LONG)(bytes / 1024);
    case E_DOWN_KB: avgl_stat_total(AVGL_ST_GET, &count, &bytes); return (LONG)(bytes / 1024);
    case E_PRESENTS: avgl_stat_total(AVGL_ST_PRESENT, &count, &bytes); return (LONG)count;
    case E_WAITS: return (LONG)avgl_counters.host_waits;
    case E_STOPS: return (LONG)avgl_counters.host_stops;
    case E_LATE: return (LONG)avgl_counters.late_replies;
    case E_OPEN_FAIL: return (LONG)avgl_counters.open_failures;
    case E_FALLBACKS: return (LONG)avgl_counters.fallbacks;
    /* read without the registry lock: a value may be one release behind */
    case E_REL_CONTEXTS: return tel_sd ? (LONG)tel_sd->registry.contexts : 0;
    case E_REL_RESOURCES: return tel_sd ? (LONG)tel_sd->registry.resources : 0;
    case E_REL_KB: return tel_sd ? (LONG)(tel_sd->registry.bytes / 1024) : 0;
    }
    return 0;
}

static IPTR tel_get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    ULONG idx;
    Hidd_Telemetry_Switch(msg->attrID, idx)
    {
    case aoHidd_Telemetry_EntryCount:
        *msg->storage = E_COUNT;
        return TRUE;
    }
    return OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

static IPTR tel_entry(OOP_Class *cl, OOP_Object *o, struct pHidd_Telemetry_GetEntryAttribs *msg)
{
    struct Library *UtilityBase = tel_sd ? tel_sd->UtilityBase : NULL;
    struct TagItem *tstate = msg->tags, *tag;
    (void)cl; (void)o;
    if (msg->index >= E_COUNT || !UtilityBase)
        return FALSE;
    while ((tag = NextTagItem(&tstate)))
    {
        switch (tag->ti_Tag)
        {
        case tHidd_Telemetry_EntryID:       *(CONST_STRPTR *)tag->ti_Data = entry_names[msg->index]; break;
        case tHidd_Telemetry_EntryUnits:    *(ULONG *)tag->ti_Data = vHW_TelemetryUnit_Raw; break;
        case tHidd_Telemetry_EntryMin:      *(LONG *)tag->ti_Data = 0; break;
        case tHidd_Telemetry_EntryMax:      *(LONG *)tag->ti_Data = 0; break;
        case tHidd_Telemetry_EntryValue:    *(LONG *)tag->ti_Data = entry_value(msg->index); break;
        case tHidd_Telemetry_EntryReadOnly: *(BOOL *)tag->ti_Data = TRUE; break;
        }
    }
    return TRUE;
}

static OOP_Class *tel_class;
static OOP_Object *tel_object, *tel_root;

void avgl_telemetry_start(struct virglstaticdata *sd)
{
    OOP_AttrBase MetaAttrBase = 0;
    struct OOP_MethodDescr rootMethods[] =
    {
        { (OOP_MethodFunc)tel_get, moRoot_Get },
        { NULL, 0 }
    };
    struct OOP_MethodDescr telMethods[] =
    {
        { (OOP_MethodFunc)tel_entry, moHidd_Telemetry_GetEntryAttribs },
        { NULL, 0 }
    };
    struct OOP_InterfaceDescr ifd[] =
    {
        { rootMethods, IID_Root, num_Root_Methods },
        { telMethods, IID_Hidd_Telemetry, num_Hidd_Telemetry_Methods },
        { NULL, NULL, 0 }
    };
    /* the tags are filled in once the Meta attribute base is known */
    struct TagItem classTags[] =
    {
        { TAG_IGNORE, (IPTR)CLID_Hidd_Telemetry },
        { TAG_IGNORE, (IPTR)ifd                 },
        { TAG_IGNORE, sizeof(IPTR)              },
        { TAG_DONE,   0                         }
    };

    Forbid();
    if (tel_object || tel_class)
    {
        Permit();
        return;
    }
    tel_sd = sd;
    Permit();

    if (!started)
    {
        struct Library *DOSBase = OpenLibrary("dos.library", 36);
        if (DOSBase)
        {
            struct DateStamp ds;
            DateStamp(&ds);
            started = (ULONG)(ds.ds_Days * 1440 + ds.ds_Minute);
            CloseLibrary(DOSBase);
        }
    }
    if (!OOP_FindClass(CLID_Hidd_Telemetry))
        return;     /* telemetry.hidd not there yet: tried again later */
    telHiddAB = OOP_ObtainAttrBase(IID_Hidd);
    telTelemetryAB = OOP_ObtainAttrBase(IID_Hidd_Telemetry);
    MetaAttrBase = OOP_ObtainAttrBase(IID_Meta);
    if (!telHiddAB || !telTelemetryAB || !MetaAttrBase)
        goto fail;
    classTags[0].ti_Tag = aMeta_SuperID;
    classTags[1].ti_Tag = aMeta_InterfaceDescr;
    classTags[2].ti_Tag = aMeta_InstSize;
    tel_class = (OOP_Class *)OOP_NewObject(NULL, CLID_HiddMeta, classTags);
    OOP_ReleaseAttrBase(IID_Meta);
    MetaAttrBase = 0;
    if (!tel_class)
        goto fail;
    tel_root = OOP_NewObject(NULL, CLID_Hidd_System, NULL);
    if (!tel_root)
        tel_root = OOP_NewObject(NULL, CLID_HW_Root, NULL);
    if (tel_root)
    {
        struct TagItem tags[] =
        {
            { aHidd_Name,         (IPTR)"virgl.hidd"            },
            { aHidd_HardwareName, (IPTR)"VirGL client counters" },
            { aHidd_ProducerName, (IPTR)"AROS"                  },
            { TAG_DONE,           0                             }
        };
        tel_object = HW_AddDriver(tel_root, tel_class, tags);
    }
    if (tel_object)
        return;
    D(bug("[virgl] no telemetry object\n"));
fail:
    if (MetaAttrBase)
        OOP_ReleaseAttrBase(IID_Meta);
    if (tel_class)
    {
        OOP_DisposeObject((OOP_Object *)tel_class);
        tel_class = NULL;
    }
    if (telTelemetryAB)
        OOP_ReleaseAttrBase(IID_Hidd_Telemetry);
    if (telHiddAB)
        OOP_ReleaseAttrBase(IID_Hidd);
    telHiddAB = telTelemetryAB = 0;
}

void avgl_telemetry_stop(struct virglstaticdata *sd)
{
    (void)sd;
    if (tel_object && tel_root)
        HW_RemoveDriver(tel_root, tel_object);
    tel_object = NULL;
    if (tel_class)
        OOP_DisposeObject((OOP_Object *)tel_class);
    tel_class = NULL;
    if (telTelemetryAB)
        OOP_ReleaseAttrBase(IID_Hidd_Telemetry);
    if (telHiddAB)
        OOP_ReleaseAttrBase(IID_Hidd);
    telHiddAB = telTelemetryAB = 0;
}
