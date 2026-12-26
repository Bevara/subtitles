/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / subtitle filter
 *
 *  Subtitle files, and the text tracks of films, as one WebVTT file: what the
 *  <track> element of a page shows over its video. It leaves once the source is
 *  read to its end, sorted by time.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>
#include <string.h>

#include "subs.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

typedef struct
{
	GF_FilterPid *ipid, *opid;
	Bool file, done;
	u32 codec, timescale;
	s64 delay;
	Subs subs;
} GF_SubsCtx;

static void header_of_track(GF_SubsCtx *ctx)
{
	const GF_PropertyValue *p = gf_filter_pid_get_property(ctx->ipid, GF_PROP_PID_DECODER_CONFIG);
	const char *s, *e;
	if (ctx->subs.header.n || (ctx->codec != GF_CODECID_WEBVTT) || !p || !p->value.data.ptr)
		return;
	/* "WEBVTT", then the style sheets, if any */
	s = (const char *)p->value.data.ptr;
	e = s + strnlen(s, p->value.data.size);
	while ((s < e) && (*s != '\n'))
		s++;
	while ((e > s) && ((e[-1] == '\n') || (e[-1] == '\r') || (e[-1] == ' ')))
		e--;
	if (e > s)
	{
		text_add(&ctx->subs.header, s, e - s);
		text_str(&ctx->subs.header, "\n");
	}
}

static GF_Err subsdec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	const GF_PropertyValue *p;
	GF_SubsCtx *ctx = (GF_SubsCtx *)gf_filter_get_udta(filter);
	if (is_remove)
	{
		if (ctx->opid)
		{
			gf_filter_pid_remove(ctx->opid);
			ctx->opid = NULL;
		}
		ctx->ipid = NULL;
		return GF_OK;
	}
	if (!gf_filter_pid_check_caps(pid))
		return GF_NOT_SUPPORTED;
	/* one track: the first of the film */
	if (ctx->ipid && (ctx->ipid != pid))
		return GF_NOT_SUPPORTED;
	ctx->ipid = pid;
	p = gf_filter_pid_get_property(pid, GF_PROP_PID_STREAM_TYPE);
	ctx->file = (p && (p->value.uint == GF_STREAM_FILE)) ? GF_TRUE : GF_FALSE;
	gf_filter_pid_set_framing_mode(pid, GF_TRUE);
	if (!ctx->file)
	{
		p = gf_filter_pid_get_property(pid, GF_PROP_PID_CODECID);
		ctx->codec = p ? p->value.uint : 0;
		p = gf_filter_pid_get_property(pid, GF_PROP_PID_TIMESCALE);
		ctx->timescale = (p && p->value.uint) ? p->value.uint : 1000;
		p = gf_filter_pid_get_property(pid, GF_PROP_PID_DELAY);
		ctx->delay = p ? p->value.longsint : 0;
		header_of_track(ctx);
	}
	if (!ctx->opid)
	{
		ctx->opid = gf_filter_pid_new(filter);
		if (!ctx->opid)
			return GF_OUT_OF_MEM;
	}
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_FILE));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_FILE_EXT, &PROP_STRING("vtt"));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_MIME, &PROP_STRING("text/vtt"));
	return GF_OK;
}

static Bool subsdec_process_event(GF_Filter *filter, const GF_FilterEvent *evt)
{
	GF_SubsCtx *ctx = (GF_SubsCtx *)gf_filter_get_udta(filter);
	GF_FilterEvent e;
	if (ctx->file || (evt->base.type != GF_FEVT_PLAY) || !ctx->ipid)
		return ctx->file;
	/* the whole of the track, whatever is asked of the file made of it */
	gf_filter_pid_init_play_event(ctx->ipid, &e, 0, 1.0, "SubsDec");
	gf_filter_pid_send_event(ctx->ipid, &e);
	return GF_TRUE;
}

static GF_Err subsdec_fail(GF_Filter *filter, GF_SubsCtx *ctx, int res)
{
	const GF_Err e = (res == SUBS_ERR_MEMORY) ? GF_OUT_OF_MEM : GF_NON_COMPLIANT_BITSTREAM;
	GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[SubsDec] %s\n", ctx->subs.message[0] ? ctx->subs.message : (res == SUBS_ERR_MEMORY) ? "Out of memory" : (res == SUBS_ERR_EMPTY) ? "No subtitle in this source" : "Damaged file"));
	ctx->done = GF_TRUE;
	subs_free(&ctx->subs);
	gf_filter_setup_failure(filter, e);
	return e;
}

static GF_Err subsdec_send(GF_Filter *filter, GF_SubsCtx *ctx)
{
	Text out;
	GF_FilterPacket *dst;
	u8 *output;
	int res;
	memset(&out, 0, sizeof(out));
	res = subs_write(&ctx->subs, &out);
	if (res)
	{
		text_free(&out);
		return subsdec_fail(filter, ctx, res);
	}
	GF_LOG(GF_LOG_INFO, GF_LOG_CODEC, ("[SubsDec] %s: %u subtitles\n", ctx->subs.kind ? ctx->subs.kind : "text track", (u32)ctx->subs.cues));
	ctx->done = GF_TRUE;
	dst = gf_filter_pck_new_alloc(ctx->opid, (u32)out.n, &output);
	if (dst)
	{
		memcpy(output, out.s, out.n);
		gf_filter_pck_set_framing(dst, GF_TRUE, GF_TRUE);
		gf_filter_pck_set_sap(dst, GF_FILTER_SAP_1);
		gf_filter_pck_send(dst);
	}
	text_free(&out);
	subs_free(&ctx->subs);
	gf_filter_pid_set_eos(ctx->opid);
	return dst ? GF_EOS : GF_OUT_OF_MEM;
}

static GF_Err subsdec_process(GF_Filter *filter)
{
	GF_SubsCtx *ctx = (GF_SubsCtx *)gf_filter_get_udta(filter);
	GF_FilterPacket *pck;
	const u8 *data;
	u32 size = 0;
	int res = SUBS_OK;

	if (ctx->done)
		return GF_EOS;
	if (!ctx->ipid)
		return GF_OK;
	while ((pck = gf_filter_pid_get_packet(ctx->ipid)))
	{
		data = gf_filter_pck_get_data(pck, &size);
		if (ctx->file)
			res = data ? subs_read(&ctx->subs, data, size) : SUBS_ERR_DATA;
		else if (data && size)
		{
			const u64 cts = gf_filter_pck_get_cts(pck);
			const s64 at = (cts == GF_FILTER_NO_TS) ? 0 : (s64)cts + ctx->delay;
			const u32 lasts = gf_filter_pck_get_duration(pck);
			const s64 start = at * 1000 / (s64)ctx->timescale, end = (at + lasts) * 1000 / (s64)ctx->timescale;
			switch (ctx->codec)
			{
			case GF_CODECID_TX3G:
				res = subs_tx3g(&ctx->subs, data, size, start, end);
				break;
			case GF_CODECID_WEBVTT:
				res = subs_wvtt(&ctx->subs, data, size, start, end);
				break;
			case GF_CODECID_SUBS_XML:
				res = subs_document(&ctx->subs, data, size, start, end);
				/* a damaged document is one subtitle less */
				if (res == SUBS_ERR_DATA)
					res = SUBS_OK;
				break;
			default:
				res = subs_plain(&ctx->subs, data, size, start, end);
				break;
			}
		}
		gf_filter_pid_drop_packet(ctx->ipid);
		if (res)
			return subsdec_fail(filter, ctx, res);
		if (ctx->file)
			return subsdec_send(filter, ctx);
	}
	if (gf_filter_pid_is_eos(ctx->ipid))
		return ctx->file ? subsdec_fail(filter, ctx, SUBS_ERR_DATA) : subsdec_send(filter, ctx);
	return GF_OK;
}

static void subsdec_finalize(GF_Filter *filter)
{
	GF_SubsCtx *ctx = (GF_SubsCtx *)gf_filter_get_udta(filter);
	subs_free(&ctx->subs);
}

static const char *subsdec_probe_data(const u8 *data, u32 size, GF_FilterProbeScore *score)
{
	/* .stl is a 3D model more often than subtitles: the content decides */
	if (subs_probe(data, size) == SUBS_UNKNOWN)
		return NULL;
	*score = GF_FPROBE_SUPPORTED;
	return "application/x-subtitles";
}

static const GF_FilterCapability SubsDecCaps[] =
	{
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, "srt|vtt|ass|ssa|ttml|dfxp|itt|scc"),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_MIME, "application/x-subtitles"),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_OUTPUT, GF_PROP_PID_FILE_EXT, "vtt"),
		CAP_STRING(GF_CAPS_OUTPUT, GF_PROP_PID_MIME, "text/vtt"),
		{0},
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_TEXT),
		CAP_BOOL(GF_CAPS_INPUT_EXCLUDED, GF_PROP_PID_UNFRAMED, GF_TRUE),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_TX3G),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_WEBVTT),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_SUBS_XML),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_SUBS_TEXT),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_SIMPLE_TEXT),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_OUTPUT, GF_PROP_PID_FILE_EXT, "vtt"),
		CAP_STRING(GF_CAPS_OUTPUT, GF_PROP_PID_MIME, "text/vtt"),
};

GF_FilterRegister SubsDecoderRegister = {
	.name = "subsdec",
	GF_FS_SET_DESCRIPTION("Subtitle reader")
		GF_FS_SET_HELP("This filter reads subtitle files and the text tracks of films, and gives them as one WebVTT file, that the track element of a page shows over its video.")
			.private_size = sizeof(GF_SubsCtx),
	.flags = GF_FS_REG_HIDE_WEIGHT,
	SETCAPS(SubsDecCaps),
	.finalize = subsdec_finalize,
	.configure_pid = subsdec_configure_pid,
	.process = subsdec_process,
	.process_event = subsdec_process_event,
	.probe_data = subsdec_probe_data,
};

const GF_FilterRegister *EMSCRIPTEN_KEEPALIVE subsdec_register(GF_FilterSession *session)
{
	return &SubsDecoderRegister;
}
#include "filter_register.h"
__attribute__((constructor))
void register_subsdec(void) {
    gf_filter_auto_register("subsdec", subsdec_register);
}
