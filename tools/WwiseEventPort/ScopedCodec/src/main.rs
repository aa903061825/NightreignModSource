use std::{env, fs, path::Path};
use deku::prelude::*;
use eldennr_rewwise_music_recovery::HIRCObject;
fn u32at(b:&[u8],p:usize)->Result<u32,Box<dyn std::error::Error>> {Ok(u32::from_le_bytes(b.get(p..p+4).ok_or("truncated u32")?.try_into()?))}
fn main()->Result<(),Box<dyn std::error::Error>> {
 let a:Vec<String>=env::args().collect();
 if a.len()!=4 {return Err("Usage: codec <dump-runtime|dump-music|dump-stmg|encode-node|decode-node|encode-stmg> <input> <new-output>".into());}
 if Path::new(&a[3]).exists(){return Err("output already exists".into());}
 if a[1]=="encode-stmg" {
  let j:serde_json::Value=serde_json::from_slice(&fs::read(&a[2])?)?;
  let arr=j.get("sections").and_then(|x|x.as_array()).ok_or("missing sections")?;
  if arr.len()!=1 {return Err("exactly one STMG section required".into())}
  let mut s:eldennr_rewwise_music_recovery::Section=serde_json::from_value(arr[0].clone())?;
  s.update()?;let mut b=s.to_bytes()?;
  if &b[..4]!=b"STMG" {return Err("only STMG encoding is supported".into())}
  let size=(b.len()-8) as u32;b[4..8].copy_from_slice(&size.to_le_bytes());
  let ((rest,bit),_)=eldennr_rewwise_music_recovery::Section::from_bytes((&b,0))?;
  if !rest.is_empty()||bit!=0 {return Err("STMG readback has trailing bytes".into())}
  fs::write(&a[3],b)?;println!("ENCODED_TYPED_STMG");return Ok(())
 }
 if a[1]=="encode-node" {
  let mut n:HIRCObject=serde_json::from_slice(&fs::read(&a[2])?)?;
  n.update()?;
  let mut b=n.to_bytes()?;let size=(b.len()-5) as u32;b[1..5].copy_from_slice(&size.to_le_bytes());
  let ((rest,bit),fresh)=HIRCObject::from_bytes((&b,0))?;
  if !rest.is_empty() || bit!=0 {return Err("encoded node has unread bytes".into());}
  if fresh.size!=size {return Err("encoded node size mismatch".into());}
  fs::write(&a[3],b)?; println!("ENCODED_TYPED_HIRC {}",fresh.id.as_hash());return Ok(())
 }
 let b=fs::read(&a[2])?;
 if a[1]=="dump-runtime" {
  let mut pos=0usize;let mut sections=Vec::new();let mut version=None;
  while pos<b.len(){
   let len=u32at(&b,pos+4)? as usize;let end=pos.checked_add(8+len).ok_or("chunk overflow")?;
   if end>b.len(){return Err("truncated bank chunk".into())}
   let tag=&b[pos..pos+4];
   if tag==b"BKHD" {let v=u32at(&b,pos+8)?;if v!=135{return Err(format!("unsupported bank version {}",v).into())}version=Some(v);}
   if tag==b"HIRC" || tag==b"STMG" {
    let ((rest,bit),section)=eldennr_rewwise_music_recovery::Section::from_bytes((&b[pos..end],0))?;
    if !rest.is_empty()||bit!=0{return Err("unconsumed typed runtime section".into())}
    sections.push(section);
   }
   pos=end;
  }
  if version!=Some(135) || sections.is_empty(){return Err("missing measured bank header or runtime sections".into())}
  fs::write(&a[3],serde_json::to_vec_pretty(&serde_json::json!({"schema":"EldenNR.WwiseRuntimeSections.v1","bankVersion":135,"sections":sections}))?)?;
  println!("DECODED_TYPED_RUNTIME_SECTIONS");return Ok(())
 }
 if a[1]=="decode-node" {
  let ((rest,bit),n)=HIRCObject::from_bytes((&b,0))?;if !rest.is_empty()||bit!=0{return Err("node trailing bytes".into())}
  fs::write(&a[3],serde_json::to_vec_pretty(&serde_json::to_value(&n)?)?)?;return Ok(())
 }
 if a[1]=="dump-stmg" {
  let mut pos=0usize;let mut sections=Vec::new();
  while pos<b.len(){let len=u32at(&b,pos+4)? as usize;let end=pos+8+len;if end>b.len(){return Err("truncated init bank chunk".into())}
   if &b[pos..pos+4]==b"STMG" {let ((rest,bit),section)=eldennr_rewwise_music_recovery::Section::from_bytes((&b[pos..end],0))?;if !rest.is_empty()||bit!=0{return Err("unconsumed STMG bytes".into())};sections.push(section);}
   pos=end;
  }
  if sections.len()!=1 {return Err("Expected exactly one STMG section".into())}
  fs::write(&a[3],serde_json::to_vec_pretty(&serde_json::json!({"sections":sections}))?)?;
  println!("DECODED_TYPED_STMG");return Ok(())
 }
 if a[1]!="dump-music" {return Err("unknown command".into())}
 let mut pos=0usize;let mut objects=Vec::new();let mut index=Vec::new();let mut version=0;
 while pos<b.len(){let size=u32at(&b,pos+4)? as usize;let end=pos.checked_add(8+size).ok_or("chunk overflow")?;if end>b.len(){return Err("truncated chunk".into())}
  let tag=&b[pos..pos+4];if tag==b"BKHD" {version=u32at(&b,pos+8)?;if version!=135{return Err(format!("unsupported bank version {}",version).into())}}
  if tag==b"HIRC" {let count=u32at(&b,pos+8)?;let mut at=pos+12;
   for _ in 0..count {let typ=*b.get(at).ok_or("truncated HIRC")?;let size=u32at(&b,at+1)? as usize;let last=at+5+size;if last>end{return Err("HIRC outside chunk".into())};let id=u32at(&b,at+5)?;
    index.push(serde_json::json!({"id":id,"type":typ,"offset":at,"length":size+5}));
    if (10..=13).contains(&typ) {let ((rest,bit),n)=HIRCObject::from_bytes((&b[at..last],0))?;if !rest.is_empty()||bit!=0{return Err(format!("unconsumed music node {}",id).into())};objects.push(n);}
    at=last;
   }if at!=end{return Err("HIRC section trailing bytes".into())}
  }pos=end;
 }
 fs::write(&a[3],serde_json::to_vec_pretty(&serde_json::json!({"bankVersion":version,"source":a[2],"objects":objects,"index":index}))?)?;
 println!("DECODED_TYPED_MUSIC_NODES {}",objects.len());Ok(())
}
