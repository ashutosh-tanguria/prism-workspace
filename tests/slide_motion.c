#include "../ui/main.c"
#include <assert.h>

static cairo_surface_t *solid(double red, double blue) {
    cairo_surface_t *bitmap = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 96, 54);
    cairo_t *c = cairo_create(bitmap);
    cairo_set_source_rgb(c, red, 0, blue);
    cairo_paint(c);
    cairo_destroy(c);
    return bitmap;
}
static guint32 sample(cairo_surface_t *image, int x) {
    cairo_surface_flush(image);
    return ((guint32 *)cairo_image_surface_get_data(image))[96 * 27 + x];
}
int main(void) {
    assert(slide_duration(FALSE, 160) == 0);
    assert(slide_duration(TRUE, 0) == 0);
    assert(slide_duration(TRUE, 320) == 660000);
    SlideMotion m = {.before=solid(1,0), .after=solid(0,1), .width=96, .height=54, .duration=1000, .transition_time=1000};
    cairo_surface_t *image = solid(0, 0);
    cairo_t *c = cairo_create(image);
    for (int effect=1; effect<=4; effect++) {
        m.transition=effect;
        for (int dir=-1; dir<=1; dir+=2) {
            m.direction=dir;
            m.progress=0;
            slide_frame_draw(c,&m);
            assert(sample(image,15) == 0xffff0000);
            m.progress=.5;
            slide_frame_draw(c,&m);
            if (effect == 2 || effect == 3) {
                assert(sample(image,dir>0?15:70) == 0xffff0000);
                assert(sample(image,dir>0?70:15) == 0xff0000ff);
            } else {
                guint32 px=sample(image,15);
                assert((px&255)>120 && (px&255)<135 && ((px>>16)&255)>120);
            }
            m.progress=1;
            slide_frame_draw(c,&m);
            assert(sample(image,15)==0xff0000ff);
        }
    }
    m.transition=0;
    m.transition_time=0;
    m.count=1;
    m.cues[0]=(SlideCue){.scene=solid(1,0),.effect=2,.duration=1000};
    m.progress=0;
    slide_frame_draw(c,&m);
    assert(sample(image,15)==0xff0000ff);
    m.progress=1;
    slide_frame_draw(c,&m);
    assert(sample(image,15)==0xffff0000);
    cairo_destroy(c);
    cairo_surface_destroy(image);
    cairo_surface_destroy(m.before);
    cairo_surface_destroy(m.after);
    cairo_surface_destroy(m.cues[0].scene);

    J *deck = project(SLIDES, 2, "", 0);
    J *page = at(field(deck, "pages"), 0);
    J *layers = field(page, "layers");
    push(layers, json_tokener_parse("{\"type\":0,\"x\":0,\"y\":0,\"w\":40,\"h\":54,\"text\":\"\",\"entrance\":1,\"durationMs\":100}"));
    push(layers, json_tokener_parse("{\"type\":0,\"x\":55,\"y\":0,\"w\":40,\"h\":54,\"text\":\"\",\"entrance\":2,\"durationMs\":200,\"delayMs\":200}"));
    assert(valid_project(deck));
    SlideMotion *seq = g_new0(SlideMotion, 1);
    seq->width = 96;
    seq->height = 54;
    seq->after = solid(0, 1);
    assert(slide_record_cues(seq, page, 160));
    assert(seq->count == 2 && seq->duration == 400000);
    image = solid(0, 0);
    c = cairo_create(image);
    json_object_array_del_idx(layers, 0, 1);
    setj(at(layers, 0), "delayMs", jd(5001));
    assert(!valid_project(deck));
    json_object_put(deck);
    seq->progress = .4;
    slide_frame_draw(c, seq);
    assert(sample(image, 15) != 0xff0000ff && sample(image, 70) == 0xff0000ff);
    seq->progress = 1.;
    slide_frame_draw(c, seq);
    assert(sample(image, 15) == sample(image, 70));
    cairo_destroy(c);
    cairo_surface_destroy(image);
    slide_motion_free(seq);
}
