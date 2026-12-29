"""Run the Win7 entry and media tests on local, synthetic input only."""
import argparse
from pathlib import Path
from subprocess import run
from zipfile import ZipFile, ZIP_DEFLATED

def fixtures(folder):
    rel='http://schemas.openxmlformats.org/officeDocument/2006/relationships'
    package='http://schemas.openxmlformats.org/package/2006/relationships'
    office='application/vnd.openxmlformats-officedocument.'
    def write(f,contents,types):
        with ZipFile(folder/f,'w',ZIP_DEFLATED) as z:
            media=''.join(f'<Override PartName="/{k}" ContentType="{office}{v}+xml"/>' for k,v in types.items())
            z.writestr('[Content_Types].xml',
                '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
                '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
                '<Default Extension="xml" ContentType="application/xml"/>'+media+'</Types>')
            first=next(iter(types))
            z.writestr('_rels/.rels',f'<Relationships xmlns="{package}"><Relationship Id="rId1" '
                f'Type="{rel}/officeDocument" Target="{first}"/></Relationships>')
            for path,text in contents.items():
                z.writestr(path,text.encode('utf8'))
    word='word/document.xml'
    doc='<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>'
    for n in range(2):
        doc+='<w:p><w:r>'+('<w:br w:type="page"/>' if n else '')
        doc+=f'<w:t>WinkNya · 测试 {n+1}</w:t></w:r></w:p>'
    write('pages.docx',{word:doc+'</w:body></w:document>'},{word:'wordprocessingml.document.main'})
    p='http://schemas.openxmlformats.org/presentationml/2006/main'
    a='http://schemas.openxmlformats.org/drawingml/2006/main'
    main='ppt/presentation.xml'
    content={main:f'<p:presentation xmlns:p="{p}" xmlns:r="{rel}"><p:sldIdLst>'
                  '<p:sldId id="256" r:id="rId1"/><p:sldId id="257" r:id="rId2"/></p:sldIdLst>'
                  '<p:sldSz cx="12192000" cy="6858000"/></p:presentation>'}
    types={main:'presentationml.presentation.main'}
    links=f'<Relationships xmlns="{package}">'
    for n,color in enumerate(['195BD9','E4523A'],1):
        slide=f'ppt/slides/slide{n}.xml'
        types[slide]='presentationml.slide'
        links+=f'<Relationship Id="rId{n}" Type="{rel}/slide" Target="slides/slide{n}.xml"/>'
        content[slide]=(f'<p:sld xmlns:p="{p}" xmlns:a="{a}"><p:cSld><p:spTree><p:sp>'
            '<p:spPr><a:xfrm><a:off x="952500" y="952500"/><a:ext cx="9000000" cy="4500000"/></a:xfrm>'
            f'<a:solidFill><a:srgbClr val="{color}"/></a:solidFill></p:spPr>'
            f'<p:txBody><a:p><a:r><a:t>Page {n}</a:t></a:r></a:p></p:txBody></p:sp></p:spTree></p:cSld></p:sld>')
    content['ppt/_rels/presentation.xml.rels']=links+'</Relationships>'
    write('pages.pptx',content,types)

if __name__=='__main__':
    args=argparse.ArgumentParser()
    args.add_argument('executable',type=Path)
    args.add_argument('--h264',type=Path,help='H.264/AAC test MP4 with tone throughout first second')
    opt=args.parse_args()
    binary=opt.executable.resolve()
    fixtures(binary.parent)
    run([str(binary)]+([str(opt.h264.resolve())] if opt.h264 else []),cwd=binary.parent,check=True)
