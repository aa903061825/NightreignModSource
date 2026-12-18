"""Generate only alternate numerals; copy original BC7 badge blocks verbatim elsewhere.
No font files are copied. The caller supplies a local font and official texconv.
"""
from pathlib import Path
import argparse,hashlib,json,struct,subprocess,xml.etree.ElementTree as ET
import numpy as np
from PIL import Image,ImageDraw,ImageFont
from scipy.ndimage import binary_dilation
from scipy.sparse import lil_matrix
from scipy.sparse.linalg import spsolve

def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def glyph(font,text,height):
    box=font.getbbox(text);im=Image.new('L',(box[2]-box[0],box[3]-box[1]));ImageDraw.Draw(im).text((-box[0],-box[1]),text,font=font,fill=255)
    return im.resize((round(im.width*height/im.height),height),Image.Resampling.LANCZOS)

def inpaint(rgb,mask):
    ys,xs=np.where(mask);ids=np.full(mask.shape,-1);ids[ys,xs]=np.arange(len(ys))
    a=lil_matrix((len(ys),len(ys)),dtype=float);b=np.zeros((len(ys),rgb.shape[2]))
    for k,(y,x) in enumerate(zip(ys,xs)):
        a[k,k]=4
        for dy,dx in ((-1,0),(1,0),(0,-1),(0,1)):
            yy,xx=y+dy,x+dx
            if ids[yy,xx]>=0:a[k,ids[yy,xx]]=-1
            else:b[k]+=rgb[yy,xx]
    result=rgb.copy();result[ys,xs]=spsolve(a.tocsr(),b)
    return result

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--work',type=Path,required=True);ap.add_argument('--texconv',type=Path,required=True);ap.add_argument('--font',type=Path,required=True);args=ap.parse_args()
    work=args.work;out=work/'numeral-assets';manifest=json.loads((work/'native-rank-asset-inputs.json').read_text(encoding='utf-8-sig'))
    font=ImageFont.truetype(str(args.font),52);reports=[]
    # This is the block-aligned envelope of the existing numeral, not an icon redraw.
    roi=(132,68,196,144);font5=glyph(font,'5',58)
    for entry in manifest['qualities']:
        q=entry['quality'];b=entry['binding'];source=out/f'source-{q}.dds';data=source.read_bytes()
        assert data[:4]==b'DDS ' and data[84:88]==b'DX10' and struct.unpack_from('<I',data,128)[0]==98
        assert b['width']==b['height']==b['originalWidth']==b['originalHeight']==330 and b['half']==0
        x,y=b['x'],b['y'];assert x%4==y%4==0
        native=Image.open(source).convert('RGBA');badge=native.crop((x,y,x+330,y+330));original=np.array(badge)
        fmask=Image.new('L',(330,330));fmask.paste(font5,(139,76));alpha5=np.asarray(fmask,dtype=float)/255
        mask=binary_dilation(alpha5>.025,iterations=2)
        # Include neutral bright source strokes inside the fitted glyph envelope.
        rgb=original[:,:,:3].astype(float);sat=rgb.max(2)-rgb.min(2)
        actual=(rgb.min(2)>100)&(sat<35);actual[:74]=False;actual[136:]=False;actual[:,:141]=False;actual[:,188:]=False
        mask|=binary_dilation(actual,iterations=1)
        mask[:roi[1]]=False;mask[roi[3]:]=False;mask[:,:roi[0]]=False;mask[:,roi[2]:]=False
        cleaned=inpaint(original.astype(float),mask)
        support=alpha5>.65;aa=alpha5[support,None]
        # Foreground fit against the native glyph, not a new colour palette.
        foreground=np.sum(aa*(original[support,:3]-cleaned[support,:3]*(1-aa)),axis=0)/np.sum(aa*aa)
        foreground=np.clip(foreground,0,255)
        canvas=Image.new('RGBA',(1024,1024));variants=[]
        for level in range(9):
            if level==5:im=badge.copy()
            else:
                gi=glyph(font,str(level),58);ga=Image.new('L',(330,330));ga.paste(gi,(round(163.5-gi.width/2),76));a=np.asarray(ga,dtype=float)/255
                outpix=cleaned.copy();outpix[:,:,:3]=outpix[:,:,:3]*(1-a[:,:,None])+foreground*a[:,:,None];outpix[:,:,3]=outpix[:,:,3]*(1-a)+255*a
                # Mask and new glyph are strictly inside the numeral envelope.
                im=Image.fromarray(np.clip(outpix+.5,0,255).astype('uint8'),'RGBA')
            variants.append(im);canvas.paste(im,((level%3)*336,(level//3)*336));im.save(out/f'Lv{level}-{q}.png')
        name=f'SB_AbyssRankNumerals_v11r5_{q}';png=out/f'{name}.png';canvas.save(png)
        proc=subprocess.run([str(args.texconv),'-nologo','-y','-f','BC7_UNORM','-m','1','-o',str(out),str(png)],capture_output=True,text=True,errors='replace')
        (out/f'texconv-{q}.log').write_text(proc.stdout+'\n'+proc.stderr,encoding='utf-8')
        if proc.returncode:raise RuntimeError(f'texconv failed {q}: {proc.returncode}')
        dds=out/f'{name}.dds'
        if not dds.exists():
            upper=out/f'{name}.DDS'
            if upper.exists():upper.rename(dds)
        enc=bytearray(dds.read_bytes());assert enc[84:88]==b'DX10' and struct.unpack_from('<I',enc,128)[0]==98
        changed=bytes(enc);source_width=struct.unpack_from('<I',data,16)[0];src_blocks=source_width//4;dst_blocks=256
        for level in range(9):
            dx=(level%3)*84;dy=(level//3)*84
            for row in range(83):
                a=148+((y//4+row)*src_blocks+x//4)*16;b0=148+((dy+row)*dst_blocks+dx)*16
                enc[b0:b0+83*16]=data[a:a+83*16]
            if level!=5:
                for row in range(roi[1]//4,roi[3]//4):
                    a=148+((dy+row)*dst_blocks+dx+roi[0]//4)*16;n=(roi[2]-roi[0])//4*16
                    enc[a:a+n]=changed[a:a+n]
        dds.write_bytes(enc);readback=np.asarray(Image.open(dds).convert('RGBA'))
        outside=np.ones((330,330),bool);outside[roi[1]:roi[3],roi[0]:roi[2]]=False
        for level in range(9):
            xx=(level%3)*336;yy=(level//3)*336;actual=readback[yy:yy+330,xx:xx+330]
            assert np.array_equal(actual[outside],original[outside]),f'Badge artwork changed at Lv{level}'
            if level==5:assert np.array_equal(actual,original),'Native 5 must remain pixel-identical'
        atlas=ET.Element('TextureAtlas',imagePath=b['layoutName'].rsplit('\\',1)[0]+'\\'+name+'.tif',width='1024',height='1024')
        for level in range(9):ET.SubElement(atlas,'SubTexture',name=f'MENU_MenuIcon_{7800090+level}.png',x=str((level%3)*336),y=str((level//3)*336),width='330',height='330',originalWidth='330',originalHeight='330',half='0')
        layout=out/f'{name}.layout';ET.indent(atlas);layout.write_bytes(ET.tostring(atlas,encoding='utf-8',xml_declaration=False))
        reports.append({'quality':q,'ddsSha256':sha(dds),'layoutSha256':sha(layout),'originalArtworkOutsideNumeralIdentical':True,'nativeFiveFullyIdentical':True,'numeralRegion':roi,'sourceDdsSha256':sha(source)})
    report={'status':'PASS','onlyNumeralRegionChanged':True,'nativeGeometry':{'width':330,'height':330,'half':0},'qualities':reports,'fontLocalName':font.getname(),'fontFileDistributed':False,'fontIsFittedNotProvenOriginal':True,'gameLaunched':False,'visualGameAcceptance':False}
    (out/'pixel-validation.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8');print('NUMERAL_PIXEL_READBACK_PASS')
if __name__=='__main__':main()
