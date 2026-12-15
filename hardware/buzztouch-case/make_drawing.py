import re,sys
from PIL import Image, ImageDraw, ImageFont
src=open(sys.argv[1]).read()
P={}
for m in re.finditer(r'^(\w+)\s*=\s*([-\d.]+);',src,re.M): P[m[1]]=float(m[2])
for k,e in [('in_l','pcb_l+2*fit'),('in_w','max(pcb_w,glass_w)+2*fit')]: P[k]=eval(e,{'max':max},P)
P['out_l']=P['in_l']+2*P['wall']; P['out_w']=P['in_w']+2*P['wall']
P['pcb_z']=P['face_t']+P['stack_t']; P['depth']=P['pcb_z']+P['pcb_t']+P['skirt']
g=lambda k:P[k]
S=11  # px per mm
W,H=2400,1500
im=Image.new('RGB',(W,H),'#f6f4ee'); d=ImageDraw.Draw(im)
F=lambda s:ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',s)
FB=lambda s:ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',s)
d.text((60,30),"BuzzTouch case — front bezel v2",font=FB(46),fill='#222')
d.text((60,90),"DFR0669 3.5\" touch (95 × 55.5) · FireBeetle 2 C5 + 2000 mAh go in the back shell (next)",font=F(28),fill='#555')
# front view
cx,cy=60+g('out_l')*S/2, 180+g('out_w')*S/2+20
def R(cxm,cym,l,w,**k):
    d.rounded_rectangle([cx+(cxm-l/2)*S,cy+(cym-w/2)*S,cx+(cxm+l/2)*S,cy+(cym+w/2)*S],**k)
R(0,0,g('out_l'),g('out_w'),radius=int(g('corner_r')*S),fill='#f2c230',outline='#9a7a10',width=3)
wl=g('aa_l')+2*g('window_m'); ww=g('aa_w')+2*g('window_m')
R(g('aa_off_x'),g('aa_off_y'),wl+2*g('chamfer'),ww+2*g('chamfer'),radius=int((0.8+g('chamfer'))*S),fill='#c99a12')
R(g('aa_off_x'),g('aa_off_y'),wl,ww,radius=9,fill='#0b0f14')
scr=Image.open(sys.argv[3] if len(sys.argv)>3 else 'screen_home.png').resize((int(g('aa_l')*S),int(g('aa_w')*S)))
im.paste(scr,(int(cx+(g('aa_off_x')-g('aa_l')/2)*S),int(cy+(g('aa_off_y')-g('aa_w')/2)*S)))
for sx in(-1,1):
  for sy in(-1,1):
    x,y=cx+sx*g('hole_dx')/2*S,cy+sy*g('hole_dy')/2*S; r=g('post_d')/2*S
    d.ellipse([x-r,y-r,x+r,y+r],outline='#7a5c00',width=2); 
# dims
def hdim(x0,x1,y,t):
    d.line([x0,y,x1,y],fill='#333',width=2);[d.line([x,y-10,x,y+10],fill='#333',width=2) for x in(x0,x1)]
    tw=d.textlength(t,font=F(26)); d.rectangle([(x0+x1)/2-tw/2-6,y-16,(x0+x1)/2+tw/2+6,y+16],fill='#f6f4ee'); d.text(((x0+x1)/2-tw/2,y-15),t,font=F(26),fill='#222')
def vdim(x,y0,y1,t):
    d.line([x,y0,x,y1],fill='#333',width=2);[d.line([x-10,y,x+10,y],fill='#333',width=2) for y in(y0,y1)]
    d.text((x+14,(y0+y1)/2-15),t,font=F(26),fill='#222')
L=cx-g('out_l')/2*S; Rr=cx+g('out_l')/2*S; T=cy-g('out_w')/2*S; B=cy+g('out_w')/2*S
hdim(L,Rr,B+45,f"{g('out_l'):.1f}"); vdim(Rr+30,T,B,f"{g('out_w'):.1f}")
hdim(cx-wl/2*S,cx+wl/2*S,B+95,f"window {wl:.1f} × {ww:.1f}  (active area 73.44 × 48.96)")
d.text((L,B+130),"Front view, landscape. Screen = BuzzTouch home screen at true scale. Circles = M2 posts, 90 × 50.",font=F(24),fill='#555')
# section through posts
sx0=1280; sy0=260; S2=12
d.text((sx0,180),"Section through the screw posts (end view)",font=FB(30),fill='#222')
def box(z0,z1,y0,y1,fill,out=None):
    d.rectangle([sx0+z0*S2,sy0+y0*S2,sx0+z1*S2,sy0+y1*S2],fill=fill,outline=out)
ow=g('out_w'); iw=g('in_w'); ft=g('face_t'); dp=g('depth'); lt=g('lip_t'); ld=g('lip_d')
# draw short side: vertical = y (width), horizontal = z depth
box(0,ft,0,ow,'#f2c230','#9a7a10')                         # face
box(ft,dp-ld,0,g('wall'),'#f2c230','#9a7a10'); box(ft,dp-ld,ow-g('wall'),ow,'#f2c230','#9a7a10')
box(dp-ld,dp,0,lt,'#f2c230','#9a7a10'); box(dp-ld,dp,ow-lt,ow,'#f2c230','#9a7a10')
y=lambda v:ow/2+v
d.rectangle([sx0+ft*S2,sy0+y(-g('glass_w')/2)*S2,sx0+g('pcb_z')*S2,sy0+y(g('glass_w')/2)*S2],outline='#222',width=2)  # glass behind the cut
box(g('pcb_z'),g('pcb_z')+g('pcb_t'),y(-g('pcb_w')/2),y(g('pcb_w')/2),'#1b7a2a')
for s in(-1,1):
    c=y(s*g('hole_dy')/2); box(ft,g('pcb_z'),c-g('post_d')/2,c+g('post_d')/2,'#e0b020','#9a7a10')
    box(ft+0.6,g('pcb_z')+g('pcb_t')+0.6,c-0.5,c+0.5,'#888')  # screw hint
# window gap
box(-0.05,ft,y(-ww/2),y(ww/2),'#f6f4ee')
d.polygon([(sx0,sy0+y(-ww/2-g('chamfer'))*S2),(sx0+g('chamfer')*S2,sy0+y(-ww/2)*S2),(sx0,sy0+y(-ww/2)*S2)],fill='#f6f4ee')
d.polygon([(sx0,sy0+y(ww/2+g('chamfer'))*S2),(sx0+g('chamfer')*S2,sy0+y(ww/2)*S2),(sx0,sy0+y(ww/2)*S2)],fill='#f6f4ee')
bx=sx0+dp*S2
d.rectangle([bx-ld*S2+lt*S2+2,sy0+lt*S2+2,bx+90,sy0+(ow-lt)*S2-2],outline='#4a7fd0',width=3)
d.text((bx+8,sy0+ow*S2/2-30),"back\nshell",font=F(24),fill='#4a7fd0')
by=sy0+ow*S2+40
hdim(sx0,sx0+dp*S2,by,f"depth {dp:.1f}")
notes=[f"front face {ft} mm, window chamfer {g('chamfer')} mm at 45°",
 f"glass + LCD stack {g('stack_t')} mm (measured), PCB {g('pcb_t')}",
 f"4 posts Ø{g('post_d')} clamp PCB to the glass; M2×6 self-tappers from the back",
 f"back {ld} mm thinned to {lt} mm: back shell nests in (lap joint), 4 snap windows",
 f"fit {g('fit')} mm per side, wall {g('wall')} mm, corners R{g('corner_r')}"]
for i,n in enumerate(notes): d.text((sx0,by+40+i*36),"• "+n,font=F(24),fill='#333')
d.text((sx0,by+40+5*36+20),"Glass outline (behind the cut) = black, PCB = green, posts = gold, screw = grey",font=F(22),fill='#777')
im.save(sys.argv[2]); print(P['out_l'],P['out_w'],P['depth'])
