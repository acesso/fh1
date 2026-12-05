// Small 3D for wireframe games (w3d.h).
#include <math.h>
#include "w3d.h"

float w3_len(w3_vec a) { return sqrtf(w3_dot(a, a)); }

w3_vec w3_norm(w3_vec a)
{
    const float l = w3_len(a);
    return l < 0.001f ? w3(0, 0, 1) : w3_mul(a, 1.0f / l);
}

w3_vec w3_rot_y(w3_vec v, float a)
{
    const float c = cosf(a), s = sinf(a);
    return w3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

w3_vec w3_rot_x(w3_vec v, float a)
{
    const float c = cosf(a), s = sinf(a);
    return w3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

float w3_seg_dist2(w3_vec start, w3_vec end)
{
    const w3_vec d = w3_sub(end, start);
    const float l2 = w3_dot(d, d);
    float t = l2 > 0.000001f ? -w3_dot(start, d) / l2 : 0.0f;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const w3_vec p = w3_add(start, w3_mul(d, t));
    return w3_dot(p, p);
}

w3_vec w3_view(const w3_cam_t *c, w3_vec p) { return w3_rot_x(w3_rot_y(w3_sub(p, c->pos), -c->yaw), -c->pitch); }

bool w3_project(const w3_cam_t *c, w3_vec v, int *sx, int *sy)
{
    if (v.z < c->near) return false;
    const float k = c->focal / v.z;
    const float x = c->cx + v.x * k, y = c->cy + v.y * k;
    if (x < -30000 || x > 30000 || y < -30000 || y > 30000) return false;
    *sx = (int)floorf(x + 0.5f), *sy = (int)floorf(y + 0.5f);   // (floorf: in every SDK; lroundf from 0.15)
    return true;
}

// A camera-space segment, its part behind the near plane cut off.
static void seg(const w3_cam_t *c, w3_vec a, w3_vec b, uint16_t col, w3_line_fn line, void *target)
{
    if (a.z < c->near && b.z < c->near) return;
    if (a.z < c->near) a = w3_add(a, w3_mul(w3_sub(b, a), (c->near - a.z) / (b.z - a.z)));
    else if (b.z < c->near) b = w3_add(b, w3_mul(w3_sub(a, b), (c->near - b.z) / (a.z - b.z)));
    int x0, y0, x1, y1;
    if (w3_project(c, a, &x0, &y0) && w3_project(c, b, &x1, &y1)) line(target, x0, y0, x1, y1, col);
}

void w3_line(const w3_cam_t *c, w3_vec a, w3_vec b, uint16_t col, w3_line_fn line, void *target)
{
    seg(c, w3_view(c, a), w3_view(c, b), col, line, target);
}

void w3_mesh(const w3_cam_t *c, const w3_mesh_t *m, w3_vec pos, float rot, float scale, uint16_t col, w3_line_fn line,
             void *target)
{
    w3_vec v[32];
    const int n = m->n_verts > 32 ? 32 : m->n_verts;
    for (int i = 0; i < n; i++) {
        const w3_vec p = w3_add(w3_rot_y(w3_mul(w3(m->verts[i][0], m->verts[i][1], m->verts[i][2]), scale), rot), pos);
        v[i] = w3_view(c, p);
    }
    for (int i = 0; i < m->n_edges; i++) {
        const int a = m->edges[i][0], b = m->edges[i][1];
        if (a < n && b < n) seg(c, v[a], v[b], col, line, target);
    }
}
