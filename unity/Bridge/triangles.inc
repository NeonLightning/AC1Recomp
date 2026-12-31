// Snapshot the ordered PSX draw stream before Vulkan recycles its batch buffers.
static int mesh_enabled,mesh_serial,mesh_overflow,mesh_visible;
static AC1Scene scenes[2];
static int mesh_index;
#define mesh_work scenes[mesh_index]
#define mesh_last scenes[mesh_index^1]
static void mesh_push(unsigned base,unsigned count,int tex,int semi) {
    if (!mesh_enabled || !unity || mesh_overflow) return;
    if (count > AC1_MAX_VERTS - mesh_work.count) { mesh_overflow=1; return; }
    for (unsigned i=0;i<count;i++) {
        float *v=mesh_work.vertex[mesh_work.count++];
        if (tex) memcpy(v,s_tmap[base+i].v,19*sizeof(float));
        else {
            const Vert *g=&s_vmap[base+i];
            memset(v,0,19*sizeof(float));
            v[0]=g->x; v[1]=g->y;
            v[4]=g->r; v[5]=g->g; v[6]=g->b;
            v[12]=-1;
        }
        v[19]=(float)semi;
        v[20]=s_da_x1; v[21]=s_da_y1; v[22]=s_da_x2+1; v[23]=s_da_y2+1;
    }
}
static void mesh_finish(int x,int y,int w,int h,int visible) {
    if (!mesh_enabled) return;
    mesh_visible=visible && !mesh_overflow;
    if (mesh_overflow) mesh_last.count=0;
    if (mesh_work.count && !mesh_overflow) {
        int n=mesh_work.count;
        mesh_index^=1; // publish by swapping buffers
        mesh_last.x=x; mesh_last.y=y; mesh_last.w=w; mesh_last.h=h;
        mesh_last.serial=++mesh_serial;

        if (mesh_serial<8 || mesh_serial%120==0) {
            float *v=mesh_last.vertex[n/2];
            fprintf(stdout,"AC1 mesh %d: %d vertices, display %d,%d %dx%d, clip %.0f %.0f %.0f %.0f\n",
                    mesh_serial,n,x,y,w,h,v[20],v[21],v[22],v[23]);
        }
    }
    mesh_work.count=mesh_overflow=0;
}
