/* wrapped rows: every row runs left to right, like text. Compare g0.c, where the line folds back on itself.
 * usage: ./wrap0 file [time per row], output is wrap0.png. Black on white, for printing.
 * The file has one interval per line: start end name. Times are plain numbers, the name may have spaces.
 * Blank lines and lines starting with # are skipped. See wrap0.txt
 * Intervals that overlap are stacked, each at its own level above the line.
 * A single moment that ends up on a higher level gets a dotted line down to the time line.
 * An interval that carries on to the next row gets its name repeated there, in brackets. */
#include <cairo/cairo.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CW 800 // canvas width
#define CH 600 // canvas height, at least. It grows if the stacking needs it
#define TMAR 20
#define BMAR 20
#define LMAR 30
#define RMAR 30
#define LINEWID 2
#define BARWID 8 // thickness of an interval
#define CHEV 5 // size of the continuation mark
#define FONTSZ 12
#define LEVH 32 // height of one level: a bar and its label
#define BELOW 24 // room under the line for tick labels
#define LABGAP 6 // least space between two labels on the same level
#define ROWGAP 24 // least white space between one row and the next

#define HBARNUMS 6 // most rows we go for when choosing the time per row ourselves
#define MAXROWS 10 // any more and the labels collide
#define EPS 1e-9 // guards against rounding, in rows

typedef struct /* pos_t */
{
    double x, y;
} pos_t;

typedef struct /* grid_t, all that's needed to turn a time into a position */
{
    int n; // number of rows
    double x0, y0; // start of first row
    double w; // row width
    double h; // distance between rows
    double t0; // time at start of first row
    double rowt; // time covered by one row
} grid_t;

typedef struct /* ev_t, an interval */
{
    double s, e; // start and end
    char *name;
    int lev; // level it is drawn at, 0 is nearest the line
    int r0, r1; // first and last row it is on
    double ls; // start of its label, in rows from the top
    double lw, clw; // width of its label, and of the bracketed one on later rows, in rows
} ev_t;

// which row is time t on? A time exactly on a break belongs to the start of the next row, except for the very last.
int t2row(grid_t *g, double t)
{
    int r=(int)floor((t - g->t0)/g->rowt + EPS);
    if(r>=g->n)
        r=g->n-1;
    return r;
}

// smallest round number (1, 2 or 5 times a power of ten) that is at least v. lead gets the 1, 2 or 5.
double roundup(double v, int *lead)
{
    double p=pow(10, floor(log10(v)));
    double m=v/p;
    *lead=1;
    if(m>5+EPS)
        p*=10;
    else if(m>2+EPS)
        *lead=5;
    else if(m>1+EPS)
        *lead=2;
    return *lead*p;
}

// start the first row on a multiple of rowt, and see how many rows are needed to reach tmax.
double fitrows(double tmin, double tmax, double rowt, double *t0)
{
    *t0=floor(tmin/rowt + EPS)*rowt;
    return fmax(1, ceil((tmax - *t0)/rowt - EPS));
}

// time to position: the row is the whole part, x is the remainder. No arcs.
pos_t t2pos(grid_t *g, double t)
{
    int r=t2row(g, t);
    pos_t p;
    p.x=g->x0 + ((t - g->t0)/g->rowt - r)*g->w;
    p.y=g->y0 + r*g->h;
    return p;
}

void chevron(cairo_t *cr, double x, double y) // ">" with its tip at x,y
{
    cairo_move_to(cr, x-CHEV, y-CHEV);
    cairo_line_to(cr, x, y);
    cairo_line_to(cr, x-CHEV, y+CHEV);
    cairo_stroke(cr);
}

void drawrows(cairo_t *cr, grid_t *g)
{
    int i;
    double y;
    cairo_set_line_width(cr, LINEWID);
    for(i=0;i<g->n;i++) {
        y=g->y0 + i*g->h;
        cairo_move_to(cr, g->x0, y);
        cairo_line_to(cr, g->x0 + g->w, y);
        cairo_stroke(cr);
        if(i<g->n-1) // carries on below
            chevron(cr, g->x0 + g->w + 3*CHEV, y);
        if(i>0) // carried on from above
            chevron(cr, g->x0 - 2*CHEV, y);
    }
}

void drawticks(cairo_t *cr, grid_t *g)
{
    int lead;
    double lab=roundup(g->rowt/5, &lead); // time between labels, makes for 5 or so per row
    int sub=(lead==2)? 2 : 5; // small ticks per label
    double tick=lab/sub;
    long long k, k0=ceil(g->t0/tick - EPS), k1=floor((g->t0 + g->n*g->rowt)/tick + EPS);
    char s[32];
    pos_t p;
    cairo_text_extents_t te;
    cairo_set_line_width(cr, 1);
    for(k=k0;k<=k1;k++) {
        p=t2pos(g, k*tick);
        cairo_move_to(cr, p.x, p.y);
        cairo_line_to(cr, p.x, p.y + ((k%sub)? 4 : 8));
        cairo_stroke(cr);
        if(k%sub==0) {
            snprintf(s, sizeof(s), "%.10g", k*tick);
            cairo_text_extents(cr, s, &te);
            cairo_move_to(cr, p.x - te.width/2. - te.x_bearing, p.y + 10 + FONTSZ);
            cairo_show_text(cr, s);
        }
    }
}

// by start, and the longest first if they start together, so that it gets the lower level.
int cmpev(const void *a, const void *b)
{
    const ev_t *p=a, *q=b;
    if(p->s!=q->s)
        return (p->s<q->s)? -1 : 1;
    return (p->e>q->e)? -1 : (p->e<q->e);
}

// where is the label on row r, in rows from the top? Returns 0 if there isn't one.
int label(ev_t *ev, int r, double *a, double *b)
{
    if((ev->name[0]=='\0') || (r<ev->r0) || (r>ev->r1))
        return 0;
    *a=(r==ev->r0)? ev->ls : r;
    *b=*a + ((r==ev->r0)? ev->lw : ev->clw);
    return 1;
}

// would these two get in each other's way on the same level? Bars only touching is fine.
int clash(grid_t *g, ev_t *p, ev_t *q)
{
    int r;
    double eps=EPS*g->rowt, pa, pb, qa, qb;
    if((p->s+eps<q->e) && (q->s+eps<p->e))
        return 1;
    for(r=0;r<g->n;r++)
        if(label(p, r, &pa, &pb) && label(q, r, &qa, &qb) && (pa<qb) && (qa<pb))
            return 1;
    return 0;
}

// give each interval the lowest level that's free, returns the number of levels. Sorts ev.
int setlevs(cairo_t *cr, grid_t *g, ev_t *ev, int nev)
{
    int i, j, nlev=1;
    double s, e;
    cairo_text_extents_t te, tb;
    qsort(ev, nev, sizeof(ev_t), cmpev);
    cairo_text_extents(cr, "()", &tb);
    for(i=0;i<nev;i++) {
        s=(ev[i].s - g->t0)/g->rowt;
        cairo_text_extents(cr, ev[i].name, &te);
        ev[i].r0=t2row(g, ev[i].s);
        ev[i].r1=t2row(g, ev[i].e);
        e=(ev[i].e - g->t0)/g->rowt;
        if((ev[i].r1>ev[i].r0) && (e-ev[i].r1<EPS))
            ev[i].r1--; // ends exactly on the break, nothing to draw on that row
        ev[i].ls=fmin(s, ev[i].r0 + 1 - te.x_advance/g->w); // pulled back if it would run off the row
        ev[i].lw=(te.x_advance+LABGAP)/g->w;
        ev[i].clw=(te.x_advance+tb.x_advance+LABGAP)/g->w;
        ev[i].lev=0;
        for(j=0;j<i;j++)
            if((ev[j].lev==ev[i].lev) && clash(g, ev+i, ev+j)) {
                ev[i].lev++;
                j=-1; // start over, for the next level
            }
        if(ev[i].lev>=nlev)
            nlev=ev[i].lev+1;
    }
    return nlev;
}

void setfont(cairo_t *cr)
{
    cairo_select_font_face (cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size (cr, FONTSZ);
}

// dotted line from a raised single moment down to the time line. To be drawn before any of the intervals, so it
// passes behind them.
void drawstem(cairo_t *cr, grid_t *g, ev_t *ev)
{
    double dash[]={2, 2};
    pos_t p=t2pos(g, ev->s);
    if((ev->e>ev->s) || (ev->lev==0))
        return;
    cairo_save(cr);
    cairo_set_line_width(cr, 1);
    cairo_set_dash(cr, dash, 2, 0);
    cairo_move_to(cr, p.x, p.y - ev->lev*LEVH);
    cairo_line_to(cr, p.x, p.y);
    cairo_stroke(cr);
    cairo_restore(cr);
}

// text on a white patch, so that a dotted line behind it doesn't run through the letters
void showlabel(cairo_t *cr, double x, double y, char *s)
{
    cairo_text_extents_t te;
    cairo_text_extents(cr, s, &te);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, x+te.x_bearing-1, y+te.y_bearing, te.width+2, te.height);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, s);
}

// an interval that straddles a break is drawn in pieces, one per row. Only its true ends get an upright.
void drawev(cairo_t *cr, grid_t *g, ev_t *ev)
{
    int r;
    double a, b, // start and end of the piece, in rows from the top
          s=(ev->s - g->t0)/g->rowt, e=(ev->e - g->t0)/g->rowt;
    double xa, xb, y;

    for(r=ev->r0;r<=ev->r1;r++) {
        a=fmax(s, r);
        b=fmin(e, r+1);
        xa=g->x0 + (a - r)*g->w;
        xb=g->x0 + (b - r)*g->w;
        y=g->y0 + r*g->h - BARWID - ev->lev*LEVH;
        cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
        cairo_rectangle(cr, xa, y-BARWID/2., xb-xa, BARWID);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, LINEWID);
        if(r==ev->r0) {
            cairo_move_to(cr, xa, y-BARWID);
            cairo_line_to(cr, xa, y+BARWID);
            cairo_stroke(cr);
            showlabel(cr, g->x0 + (ev->ls - r)*g->w, y-BARWID-4, ev->name);
        } else if(ev->name[0]) { // carried on from the row above
            char s2[strlen(ev->name)+3];
            sprintf(s2, "(%s)", ev->name);
            showlabel(cr, xa, y-BARWID-4, s2);
        }
        if(fabs(b-e)<EPS) {
            cairo_move_to(cr, xb, y-BARWID);
            cairo_line_to(cr, xb, y+BARWID);
            cairo_stroke(cr);
        }
    }
}

// read a number that must be followed by white space or the end of the line. Returns 0 if there isn't one.
int getnum(char **s, double *v)
{
    char *end;
    *v=strtod(*s, &end);
    if((end==*s) || !isfinite(*v) || (*end && !isspace((unsigned char)*end)))
        return 0;
    *s=end;
    return 1;
}

ev_t *readevs(char *fname, int *nev)
{
    FILE *fp=fopen(fname, "r");
    if(fp==NULL) {
        perror(fname);
        exit(EXIT_FAILURE);
    }
    char *line=NULL, *s;
    size_t cap=0, len;
    int n=0, buf=0, lnum=0;
    ev_t *ev=NULL, e;

    while(getline(&line, &cap, fp)!=-1) {
        lnum++;
        len=strlen(line);
        while(len && isspace((unsigned char)line[len-1])) // newline, also the windows sort
            line[--len]='\0';
        for(s=line; isspace((unsigned char)*s); s++);
        if((*s=='\0') || (*s=='#'))
            continue;
        if(!getnum(&s, &e.s) || !getnum(&s, &e.e)) {
            fprintf(stderr, "%s line %i: expected \"start end name\", start and end being plain numbers\n", fname, lnum);
            exit(EXIT_FAILURE);
        }
        if(e.e<e.s) {
            fprintf(stderr, "%s line %i: the end comes before the start\n", fname, lnum);
            exit(EXIT_FAILURE);
        }
        while(isspace((unsigned char)*s))
            s++;
        e.name=strdup(s);
        if(n==buf) {
            buf=buf? buf*2 : 16;
            ev=realloc(ev, buf*sizeof(ev_t));
        }
        if((ev==NULL) || (e.name==NULL)) {
            fprintf(stderr, "Out of memory\n");
            exit(EXIT_FAILURE);
        }
        ev[n++]=e;
    }
    free(line);
    fclose(fp);
    if(n==0) {
        fprintf(stderr, "%s: no intervals in there\n", fname);
        exit(EXIT_FAILURE);
    }
    *nev=n;
    return ev;
}

int main (int argc, char *argv[])
{
    int i, nev, nlev, lead;
    double rowt=0, t0, nrows;
    char *s;
    if((argc<2) || (argc>3)) {
        fprintf(stderr, "Usage: %s file [time per row]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    if(argc==3) {
        s=argv[2];
        if(!getnum(&s, &rowt) || *s || (rowt<=0)) {
            fprintf(stderr, "Time per row must be a number above 0\n");
            exit(EXIT_FAILURE);
        }
    }

    ev_t *ev=readevs(argv[1], &nev);
    double tmin=ev[0].s, tmax=ev[0].e;
    for(i=1;i<nev;i++) {
        tmin=fmin(tmin, ev[i].s);
        tmax=fmax(tmax, ev[i].e);
    }

    if(rowt>0) {
        nrows=fitrows(tmin, tmax, rowt, &t0);
        if(nrows>MAXROWS) {
            fprintf(stderr, "That would take %.0f rows, the most is %i. Use a longer time per row.\n", nrows, MAXROWS);
            exit(EXIT_FAILURE);
        }
    } else { // go up through the round numbers until it fits
        rowt=(tmax>tmin)? roundup((tmax-tmin)/HBARNUMS, &lead) : 1;
        while((nrows=fitrows(tmin, tmax, rowt, &t0))>HBARNUMS)
            rowt=roundup(rowt*1.5, &lead);
    }

    grid_t g;
    g.n=nrows;
    g.t0=t0;
    g.rowt=rowt;
    g.w=CW-LMAR-RMAR;
    g.x0=LMAR;

    // the canvas height depends on the levels, which depend on label widths, so measure on a dummy canvas first.
    cairo_surface_t *dsurf = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t *dcr = cairo_create (dsurf);
    setfont(dcr);
    nlev=setlevs(dcr, &g, ev, nev);
    cairo_destroy (dcr);
    cairo_surface_destroy (dsurf);

    double need=nlev*LEVH + BELOW; // height of what is drawn for one row
    int ch=fmax(CH, TMAR + BMAR + g.n*(need+ROWGAP));
    g.h=(double)(ch-TMAR-BMAR)/g.n;
    g.y0=TMAR + nlev*LEVH + (g.h-need)/2; // spare room is shared above and below

    cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, CW, ch);
    cairo_t *cr = cairo_create (surface);
    cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_paint (cr);
    cairo_set_source_rgb (cr, 0, 0, 0);
    setfont(cr);

    printf("%i intervals, %i rows of %.10g each, from %.10g to %.10g, %i level%s\n", nev, g.n, rowt, t0, t0+g.n*rowt, nlev, (nlev==1)? "" : "s");

    drawrows(cr, &g);
    drawticks(cr, &g);
    for(i=0;i<nev;i++)
        drawstem(cr, &g, ev+i);
    for(i=0;i<nev;i++)
        drawev(cr, &g, ev+i);

    cairo_status_t st=cairo_status(cr); // e.g. a name that isn't valid utf-8
    if(st==CAIRO_STATUS_SUCCESS)
        st=cairo_surface_write_to_png (surface, "wrap0.png");
    cairo_destroy (cr);
    cairo_surface_destroy (surface);
    if(st!=CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "Could not draw wrap0.png: %s\n", cairo_status_to_string(st));
        exit(EXIT_FAILURE);
    }
    for(i=0;i<nev;i++)
        free(ev[i].name);
    free(ev);
    return 0;
}
