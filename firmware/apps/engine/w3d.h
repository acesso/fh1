// Small 3D for wireframe games: vectors, a camera that turns (yaw, then pitch), projection to the screen, and
// meshes drawn as lines (their vertices and edges). After E-OS's wireframe3d Math3D.h (MIT, LICENSE-EOS).
// Drawing goes through a line function the game gives (lowres.h's lr_line, or its own), so it suits any picture.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { float x, y, z; } w3_vec;

static inline w3_vec w3(float x, float y, float z) { return (w3_vec){ x, y, z }; }
static inline w3_vec w3_add(w3_vec a, w3_vec b) { return (w3_vec){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static inline w3_vec w3_sub(w3_vec a, w3_vec b) { return (w3_vec){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline w3_vec w3_mul(w3_vec a, float s) { return (w3_vec){ a.x * s, a.y * s, a.z * s }; }
static inline float w3_dot(w3_vec a, w3_vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float w3_len(w3_vec a);
w3_vec w3_norm(w3_vec a);                       // length 1 (a vector too short to say: forward, +z)
w3_vec w3_rot_y(w3_vec v, float a);             // about the vertical axis (yaw)
w3_vec w3_rot_x(w3_vec v, float a);             // about the sideways axis (pitch)
// The squared distance from the origin to the segment start..end (a fast shot against a target: hit when under
// the target's radius squared, whatever the frame rate).
float w3_seg_dist2(w3_vec start, w3_vec end);

typedef struct {
    w3_vec pos;
    float yaw, pitch;
    float focal;                                // pixels
    float near;                                 // nothing nearer than this is drawn
    int cx, cy;                                 // the screen point straight ahead
} w3_cam_t;

// A world point in the camera's space (x right, y down, z ahead).
w3_vec w3_view(const w3_cam_t *c, w3_vec p);
// A camera-space point on the screen: false when nearer than near.
bool w3_project(const w3_cam_t *c, w3_vec v, int *sx, int *sy);

typedef void (*w3_line_fn)(void *target, int x0, int y0, int x1, int y1, uint16_t col);

typedef struct {
    const float (*verts)[3];
    int n_verts;
    const uint8_t (*edges)[2];
    int n_edges;
} w3_mesh_t;

// A mesh at pos, turned by rot (yaw), sized by scale, as lines; an edge with an end behind the near plane is cut
// there. At most 32 vertices.
void w3_mesh(const w3_cam_t *c, const w3_mesh_t *m, w3_vec pos, float rot, float scale, uint16_t col, w3_line_fn line,
             void *target);
// A world line, cut at the near plane.
void w3_line(const w3_cam_t *c, w3_vec a, w3_vec b, uint16_t col, w3_line_fn line, void *target);
