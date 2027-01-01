/* wrapped rows: every row runs left to right, like text. Compare g0.c, where the line folds back on itself.
 * usage: ./wrap0 file [time per row], output is wrap0.png. Black on white, for printing.
 * The file has one interval per line: start end name. The name may have spaces.
 * Times are plain numbers, or dates such as 2024-03-01, meaning the very start of that day. In a file that has dates,
 * plain numbers are years, and the time per row is in whole days, months or years: 14d, 3m or 2y.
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
#define MAXYEAR 100000 // only for files with dates
#define EPS 1e-9 // guards against rounding, in rows

typedef struct /* pos_t */
{
    double x, y;
} pos_t;

typedef enum {
    NUMBER, DAY, MONTH, YEAR, // what time is counted in. First one is for files without dates
} unit_t;

typedef struct /* grid_t, all that's needed to turn a time into a position */
{
    int n; // number of rows
    double x0, y0; // start of first row
    double w; // row width
    double h; // distance between rows
    double t0; // time at start of first row
    double rowt; // time covered by one row
    unit_t u; // unit of t0, rowt and of all the intervals
} grid_t;

typedef struct /* ev_t, an interval */
{
    double s, e; // start and end
    int sd, ed; // were they given as dates?
    int lnum; // line in the file, for complaints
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

// start the first row on a multiple of align, and see how many rows are needed to reach tmax.
double fitrows(double tmin, double tmax, double rowt, double align, double *t0)
{
    *t0=floor(tmin/align + EPS)*align;
    return fmax(1, ceil((tmax - *t0)/rowt - EPS));
}

/* Calendar. Dates are first turned into a day number, which is then turned into the unit that suits the rows.
 * Months and years aren't all equally long, but counted in their own unit they are, so rows of whole months line up. */

// day number of a date, multiples of 7 are mondays. Years are taken to start in march, so the leap day comes last.
long long date2day(long long y, int m, int d)
{
    long long era, yoe, doy;
    y-=(m<=2);
    era=((y>=0)? y : y-399)/400;
    yoe=y-era*400;
    doy=(153*(m+((m>2)? -3 : 9))+2)/5 + d-1;
    return era*146097 + yoe*365 + yoe/4 - yoe/100 + doy - 719468 + 3;
}

void day2date(long long n, long long *y, int *m, int *d) // and the reverse
{
    long long era, doe, yoe, doy, mp;
    n+=719468-3;
    era=((n>=0)? n : n-146096)/146097;
    doe=n-era*146097;
    yoe=(doe - doe/1460 + doe/36524 - doe/146096)/365;
    doy=doe - (365*yoe + yoe/4 - yoe/100);
    mp=(5*doy+2)/153;
    *d=doy - (153*mp+2)/5 + 1;
    *m=mp + ((mp<10)? 3 : -9);
    *y=yoe + era*400 + (*m<=2);
}

// first day of month number k, counting from january of the year 0
long long month2day(long long k)
{
    long long y=(k>=0)? k/12 : -((11-k)/12);
    return date2day(y, k-y*12+1, 1);
}

double year2day(double v) // 2024.5 is halfway 2024
{
    double y=floor(v);
    long long a=date2day(y, 1, 1);
    return a + (v-y)*(date2day(y+1, 1, 1)-a);
}

double day2unit(double t, unit_t u)
{
    long long y, a, n=floor(t);
    int m, d;
    if((u!=MONTH) && (u!=YEAR))
        return t;
    day2date(n, &y, &m, &d);
    if(u==MONTH) {
        a=date2day(y, m, 1);
        return y*12+m-1 + (t-a)/(month2day(y*12+m)-a);
    }
    a=date2day(y, 1, 1);
    return y + (t-a)/(date2day(y+1, 1, 1)-a);
}

// only for whole units, which is where rows start and end
long long unit2day(double t, unit_t u)
{
    return (u==YEAR)? date2day(t, 1, 1) : (u==MONTH)? month2day(t) : (long long)t;
}

// write out a time where a row starts or ends
void timestr(double t, unit_t u, char *s, size_t len)
{
    long long y;
    int m, d;
    if(u==NUMBER) {
        snprintf(s, len, "%.10g", t);
        return;
    }
    day2date(unit2day(t, u), &y, &m, &d);
    snprintf(s, len, "%04lli-%02i-%02i", y, m, d);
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

void drawtick(cairo_t *cr, grid_t *g, double t, char *s) // s is NULL for a small one
{
    pos_t p=t2pos(g, t);
    double x;
    cairo_text_extents_t te;
    cairo_move_to(cr, p.x, p.y);
    cairo_line_to(cr, p.x, p.y + (s? 8 : 4));
    cairo_stroke(cr);
    if(s) {
        cairo_text_extents(cr, s, &te);
        x=p.x - te.width/2. - te.x_bearing;
        x=fmax(2, fmin(x, CW-2-te.x_advance)); // whole dates are wide, keep them on the canvas
        cairo_move_to(cr, x, p.y + 10 + FONTSZ);
        cairo_show_text(cr, s);
    }
}

// ticks at the start of days or months. Goes through all the days and sees which ones deserve a tick.
void drawcalticks(cairo_t *cr, grid_t *g)
{
    long long n, n0=unit2day(g->t0, g->u), n1=unit2day(g->t0 + g->n*g->rowt, g->u), y, k;
    int m, d, tick, lab, step;
    char s[48];
    double months=(g->u==YEAR)? g->rowt*12 : g->rowt;
    if(g->u==DAY)
        for(step=(g->rowt>7)? 7 : 1; g->rowt/step>7; step*=2); // days between labels
    else
        for(step=(months>7)? 3 : 1; months/step>7; step*=2); // months between labels
    cairo_set_line_width(cr, 1);
    for(n=n0;n<=n1;n++) {
        day2date(n, &y, &m, &d);
        k=y*12+m-1;
        if(g->u==DAY) {
            lab=((n-n0)%step==0);
            tick=(step<28) || ((n-n0)%7==0);
        } else if(months<=3) {
            lab=(d==1) || (d==15) || ((months==1) && ((d==8) || (d==22)));
            tick=1;
        } else {
            lab=(d==1) && (k%step==0);
            tick=(d==1) && ((months<=24) || (k%3==0));
        }
        if(!lab && !tick)
            continue;
        if((g->u==DAY) || (months<=3))
            snprintf(s, sizeof(s), "%04lli-%02i-%02i", y, m, d);
        else if(step%12==0)
            snprintf(s, sizeof(s), "%lli", y);
        else
            snprintf(s, sizeof(s), "%04lli-%02i", y, m);
        drawtick(cr, g, day2unit(n, g->u), lab? s : NULL);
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
    if((g->u==DAY) || (g->u==MONTH) || ((g->u==YEAR) && (g->rowt<6))) {
        drawcalticks(cr, g);
        return;
    }
    cairo_set_line_width(cr, 1);
    for(k=k0;k<=k1;k++) {
        snprintf(s, sizeof(s), "%.10g", k*tick);
        drawtick(cr, g, k*tick, (k%sub)? NULL : s);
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

// read a time: a date or a number. Returns 0 if it's neither, or if there is no such date.
int gettime(char **s, double *v, int *isdate)
{
    int i, m, d;
    long long y, y2;
    int m2, d2;
    char *c;
    while(isspace((unsigned char)**s))
        (*s)++;
    c=*s;
    for(i=0;i<10;i++) // looks like 2024-03-01?
        if(((i==4) || (i==7))? (c[i]!='-') : !isdigit((unsigned char)c[i]))
            break;
    *isdate=(i==10) && ((c[10]=='\0') || isspace((unsigned char)c[10]));
    if(!*isdate)
        return getnum(s, v);
    y=atoi(c);
    m=atoi(c+5);
    d=atoi(c+8);
    if((m<1) || (m>12) || (d<1) || (d>31))
        return 0;
    *v=date2day(y, m, d);
    day2date(*v, &y2, &m2, &d2);
    if((y2!=y) || (m2!=m) || (d2!=d)) // e.g. 30 february
        return 0;
    *s+=10;
    return 1;
}

// if there are any dates, all times come back as day numbers
ev_t *readevs(char *fname, int *nev, int *dates)
{
    FILE *fp=fopen(fname, "r");
    if(fp==NULL) {
        perror(fname);
        exit(EXIT_FAILURE);
    }
    char *line=NULL, *s;
    size_t cap=0, len;
    int i, n=0, buf=0, lnum=0;
    ev_t *ev=NULL, e;

    *dates=0;
    while(getline(&line, &cap, fp)!=-1) {
        lnum++;
        len=strlen(line);
        while(len && isspace((unsigned char)line[len-1])) // newline, also the windows sort
            line[--len]='\0';
        for(s=line; isspace((unsigned char)*s); s++);
        if((*s=='\0') || (*s=='#'))
            continue;
        if(!gettime(&s, &e.s, &e.sd) || !gettime(&s, &e.e, &e.ed)) {
            fprintf(stderr, "%s line %i: expected \"start end name\", start and end being numbers or dates like 2024-03-01\n", fname, lnum);
            exit(EXIT_FAILURE);
        }
        e.lnum=lnum;
        *dates|=e.sd || e.ed;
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
    for(i=0;i<n;i++) {
        if(*dates) {
            if((!ev[i].sd && (fabs(ev[i].s)>MAXYEAR)) || (!ev[i].ed && (fabs(ev[i].e)>MAXYEAR))) {
                fprintf(stderr, "%s line %i: plain numbers are years when there are dates in the file, this one is too big\n", fname, ev[i].lnum);
                exit(EXIT_FAILURE);
            }
            if(!ev[i].sd)
                ev[i].s=year2day(ev[i].s);
            if(!ev[i].ed)
                ev[i].e=year2day(ev[i].e);
        }
        if(ev[i].e<ev[i].s) {
            fprintf(stderr, "%s line %i: the end comes before the start\n", fname, ev[i].lnum);
            exit(EXIT_FAILURE);
        }
    }
    *nev=n;
    return ev;
}

// the time per row as the user gives it: a number, perhaps followed by d, m or y. Returns 0 if it's no good.
int getrowt(char *s, double *rowt, unit_t *u)
{
    char *end;
    *rowt=strtod(s, &end);
    *u=NUMBER;
    if((end==s) || !isfinite(*rowt) || (*rowt<=0))
        return 0;
    if(*end=='\0')
        return 1;
    *u=(*end=='d')? DAY : (*end=='m')? MONTH : (*end=='y')? YEAR : NUMBER;
    return (*u!=NUMBER) && (end[1]=='\0');
}

// rows needed when counting in unit u. tmin and tmax are day numbers if there are dates.
double tryrows(double tmin, double tmax, double rowt, unit_t u, double *t0)
{
    double align=rowt;
    if(u==DAY) // start on a monday if it's whole weeks
        align=(fmod(rowt, 7)==0)? 7 : 1;
    return fitrows(day2unit(tmin, u), day2unit(tmax, u), rowt, align, t0);
}

int main (int argc, char *argv[])
{
    int i, nev, nlev, lead, dates;
    unit_t u=NUMBER;
    double rowt=0, t0, nrows;
    if((argc<2) || (argc>3)) {
        fprintf(stderr, "Usage: %s file [time per row]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    if((argc==3) && !getrowt(argv[2], &rowt, &u)) {
        fprintf(stderr, "Time per row must be a number above 0, or for files with dates, something like 14d, 3m or 2y\n");
        exit(EXIT_FAILURE);
    }

    ev_t *ev=readevs(argv[1], &nev, &dates);
    double tmin=ev[0].s, tmax=ev[0].e;
    for(i=1;i<nev;i++) {
        tmin=fmin(tmin, ev[i].s);
        tmax=fmax(tmax, ev[i].e);
    }

    if(rowt>0) {
        if(!dates && (u!=NUMBER)) {
            fprintf(stderr, "There are no dates in %s, so time per row must be a plain number\n", argv[1]);
            exit(EXIT_FAILURE);
        }
        if(dates) {
            if((rowt!=floor(rowt)) || (rowt>MAXYEAR)) {
                fprintf(stderr, "With dates, time per row must be whole days, months or years, e.g. 14d, 3m or 2y\n");
                exit(EXIT_FAILURE);
            }
            if(u==NUMBER)
                u=YEAR;
            if((u==MONTH) && (fmod(rowt, 12)==0)) {
                u=YEAR;
                rowt/=12;
            }
        }
        nrows=tryrows(tmin, tmax, rowt, u, &t0);
        if(nrows>MAXROWS) {
            fprintf(stderr, "That would take %.0f rows, the most is %i. Use a longer time per row.\n", nrows, MAXROWS);
            exit(EXIT_FAILURE);
        }
    } else if(dates) { // weeks, months, then years
        struct { double rowt; unit_t u; } c[]={ {7, DAY}, {14, DAY}, {1, MONTH}, {3, MONTH}, {6, MONTH}, {1, YEAR} };
        int nc=sizeof(c)/sizeof(c[0]);
        for(i=0;i<nc;i++) {
            rowt=c[i].rowt;
            u=c[i].u;
            nrows=tryrows(tmin, tmax, rowt, u, &t0);
            if(nrows<=HBARNUMS)
                break;
        }
    } else {
        rowt=(tmax>tmin)? roundup((tmax-tmin)/HBARNUMS, &lead) : 1;
        nrows=tryrows(tmin, tmax, rowt, u, &t0);
    }
    if(argc<3)
        while(nrows>HBARNUMS) { // go up through the round numbers until it fits
            rowt=roundup(rowt*1.5, &lead);
            nrows=tryrows(tmin, tmax, rowt, u, &t0);
        }
    for(i=0;i<nev;i++) {
        ev[i].s=day2unit(ev[i].s, u);
        ev[i].e=day2unit(ev[i].e, u);
    }

    grid_t g;
    g.n=nrows;
    g.t0=t0;
    g.rowt=rowt;
    g.u=u;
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

    char from[48], to[48];
    timestr(t0, u, from, sizeof(from));
    timestr(t0+g.n*rowt, u, to, sizeof(to));
    printf("%i intervals, %i rows of %.10g%s%s each, from %s to %s, %i level%s\n", nev, g.n, rowt,
            (u==DAY)? " day" : (u==MONTH)? " month" : (u==YEAR)? " year" : "", ((u==NUMBER) || (rowt==1))? "" : "s",
            from, to, nlev, (nlev==1)? "" : "s");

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
