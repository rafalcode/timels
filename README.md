# timels: a set of timeline programs using cairo and pango.

This is about displaying timelines. Essentially it's a graphical output
where the passage of time is represented 

Aluding to the widely known grammar of graphics, a certain parameter is represented or mapped onto
a measure in the graph, which in this case is the x-axis. 

The y-axis may also be used for this, but he x-axis foolows the flow of the wirtten English language so it's convenient.
Time is a single dimension, so at a simple level one axis is fine.


SO wha is a time line. Well it usually relates to a phenomenon of some duration where there are at least two time points taken. A start and and an end.
Th isis enough for a time line. However, this makes for only one time interval and so is trivial when just considering one time line. Of course when comparing two opr more 
timelines, one time interval is often interesting, but for looking within one timeline, at least two time intervals would be needed, and that requires three timepoints.

# watch for print friendliness!
Simple black and white is alredy something. No colours thanks.

# first attempt grid2v.c
this taken cfrom cairobegs, A useful building block.
Note the struct d_t with the 1D distance paramerization
the positions of the points right to left will have the position index decrease.
So, with an even number of horibars, the final position will be hbarnums*2-2!

## positional styling
Straight segments have a point type, which is the end point of the line_to() operation. And the start point? Well it's
the end point of the previous point. When it comes to curves, these are different.

# grid2vs.c
includes the section ing, i./e. dividing into ltype.

# grid2vp.c
percetnage, includes normalising by percentage. Th is in fact very easy,
you divded the displacemnt by the total length (which is in unit of pixels rtraversed)
and multiply that by 100. Then you have a distance which is 1 to 100.


# wrap0.c
Wrapped rows, all running left to right, like text. The earlier programs fold the line back on itself, so the eye has to
go right to left on every second row. Here a small > at the end of a row and at the start of the next shows that the line continues.

    make wrap0
    ./wrap0 wrap0.txt       # picks a round time per row, 6 rows at most
    ./wrap0 wrap0.txt 10    # 10 time units per row, 10 rows at most
    ./wrap0 wrap0d.txt 3m   # for files with dates: whole days, months or years per row, e.g. 14d, 3m or 2y

Output is wrap0.png, black and grey on white, so it prints well.

The input file has one interval per line: start, end and a name, which may have spaces. Blank lines and lines starting
with # are skipped. wrap0.txt and wrap0d.txt are made-up samples, the second one with dates.

    1914 1918 WW1
    1969-07-20 1969-07-20 Moon landing

- Times are plain numbers, or dates written as 2024-03-01. If there are any dates in the file, plain numbers in it are
  years, and so is a plain time per row.
- A date means the very start of that day. So for something that lasts through 31 March, give 1 April as the end.
- The same start and end gives a single moment, drawn as one upright. If it is stacked higher up, a dotted line runs down
  to its place on the time line.
- Intervals that overlap, or whose names would collide, are stacked at different heights. The picture gets taller if need be.
- An interval that carries on to the next row has its name repeated there, in brackets.
