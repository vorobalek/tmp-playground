use std::{env,fs,time::Instant,ffi::{c_int,c_uint,c_void}};
const W:usize=16;
const COUNT:usize=10000;
const CAP:usize=32768;
const B:u64=131;
const KEY:&[u8]=b"benchmark-only-hmac-key-v1";
#[link(name="crypto")]
extern "C" {
    fn EVP_sha256()->*const c_void;
    fn HMAC(md:*const c_void,key:*const c_void,key_len:c_int,data:*const u8,n:usize,out:*mut u8,len:*mut c_uint)->*mut u8;
    fn CRYPTO_memcmp(a:*const c_void,b:*const c_void,n:usize)->c_int;
}
#[inline(always)]
fn mix(mut x:u64)->u64 {
    x^=x>>30; x=x.wrapping_mul(0xbf58476d1ce4e5b9);
    x^=x>>27; x=x.wrapping_mul(0x94d049bb133111eb);
    x^(x>>31)
}
struct Record {len:usize,mac:[u8;32]}
struct Index {keys:Vec<u64>,heads:Vec<i32>,next:Vec<i32>,rec:Vec<Record>,slots:Vec<u32>,anchors:Vec<u64>,packed_next:Vec<i32>}
impl Index {
    fn new(raw:&[u8],packed:bool)->Self {
        assert_eq!(raw.len(),COUNT*44);
        let (flat,regular,slots,extra)=if packed{(0,0,CAP,COUNT)}else{(CAP,COUNT,0,0)};
        let mut idx=Self{keys:vec![0;flat],heads:vec![-1;flat],next:vec![-1;regular],rec:Vec::with_capacity(COUNT),slots:vec![0;slots],anchors:vec![0;extra],packed_next:vec![-1;extra]};
        for (i,p) in raw.chunks_exact(44).enumerate() {
            let anchor=u64::from_le_bytes(p[..8].try_into().unwrap());
            let len=u32::from_le_bytes(p[8..12].try_into().unwrap()) as usize;
            assert!(len>=W);
            let mac=p[12..44].try_into().unwrap();
            idx.rec.push(Record{len,mac});
            let mut k=mix(anchor) as usize & (CAP-1);
            if !packed {
            while idx.heads[k]!=-1 && idx.keys[k]!=anchor {k=(k+1)&(CAP-1);}
            idx.keys[k]=anchor; idx.next[i]=idx.heads[k];idx.heads[k]=i as i32;
            continue;}
            idx.anchors[i]=anchor;
            let m=mix(anchor);let tag=(m>>48) as u32;
            k=m as usize&(CAP-1);let mut slot=idx.slots[k];
            while slot!=0 && (slot>>16!=tag || idx.anchors[((slot&65535)-1) as usize]!=anchor) {
                k=(k+1)&(CAP-1);slot=idx.slots[k];
            }
            idx.packed_next[i]=(slot&65535) as i32-1;idx.slots[k]=(tag<<16)|(i as u32+1);
        }
        idx
    }
}
#[derive(Default)]
struct Result {candidates:u64,hits:u64,checksum:u64}
fn scan_range<const PACKED:bool>(data:&[u8],idx:&Index,begin:usize,end:usize)->Result {
    let mut r=Result::default();
    if begin==end {return r;}
    let mut power=1u64;
    for _ in 1..W {power=power.wrapping_mul(B);}
    let mut h=0u64;
    for &c in &data[begin..begin+W] {h=h.wrapping_mul(B).wrapping_add(c as u64);}
    // k is always masked to CAP-1; i+W is within data except at the final byte, which breaks first.
    let d=data.as_ptr(); let heads=idx.heads.as_ptr(); let keys=idx.keys.as_ptr();
    let last=end-1;
    let slots=idx.slots.as_ptr();let anchors=idx.anchors.as_ptr();
    let next=if PACKED {&idx.packed_next} else {&idx.next};
    for i in begin..=last {
        let m=mix(h);let mut k=m as usize & (CAP-1);
        unsafe {
            let mut id;
            if PACKED {
                let tag=(m>>48) as u32; let mut slot=*slots.add(k);
                while slot!=0 && (slot>>16!=tag || *anchors.add(((slot&65535)-1) as usize)!=h) {
                    k=(k+1)&(CAP-1);slot=*slots.add(k);
                }
                id=(slot&65535) as i32-1;
            } else {
                id=*heads.add(k);
                while id!=-1 && *keys.add(k)!=h {k=(k+1)&(CAP-1);id=*heads.add(k);}
            }
            while id!=-1 {
                let rec=&idx.rec[id as usize];
                if rec.len<=data.len()-i {
                    r.candidates+=1;
                    let mut mac=[0u8;32];let mut len=0;
                    let got=HMAC(EVP_sha256(),KEY.as_ptr().cast(),KEY.len() as c_int,d.add(i),rec.len,mac.as_mut_ptr(),&mut len);
                    assert!(!got.is_null() && len==32);
                    if CRYPTO_memcmp(mac.as_ptr().cast(),rec.mac.as_ptr().cast(),32)==0 {
                        r.hits+=1;r.checksum=r.checksum.wrapping_add((i as u64).wrapping_mul(1000003).wrapping_add(id as u64));
                    }
                }
                id=next[id as usize];
            }
            if i==last {break;}
            h=h.wrapping_sub((*d.add(i) as u64).wrapping_mul(power)).wrapping_mul(B).wrapping_add(*d.add(i+W) as u64);
        }
    }
    r
}
fn scan<const PACKED:bool>(data:&[u8],idx:&Index,workers:usize)->Result {
    if data.len()<W {return Result::default();}
    let total=data.len()-W+1;
    if workers==1 {return scan_range::<PACKED>(data,idx,0,total);}
    std::thread::scope(|s|{
        let mut handles=Vec::with_capacity(workers-1);
        for w in 1..workers {
            handles.push(s.spawn(move || scan_range::<PACKED>(data,idx,total*w/workers,total*(w+1)/workers)));
        }
        let mut r=scan_range::<PACKED>(data,idx,0,total/workers);
        for h in handles {let b=h.join().unwrap();r.candidates+=b.candidates;r.hits+=b.hits;r.checksum=r.checksum.wrapping_add(b.checksum);}
        r
    })
}
include!("ac.rs");
fn ac_scan<const PACKED:bool>(data:&[u8],idx:&AC,workers:usize)->Result {
    if data.len()<W {return Result::default();}
    let total=data.len()-W+1;
    if workers==1 {return ac_range::<PACKED>(data,idx,0,total);}
    std::thread::scope(|s|{
        let mut handles=Vec::with_capacity(workers-1);
        for w in 1..workers {
            handles.push(s.spawn(move || ac_range::<PACKED>(data,idx,total*w/workers,total*(w+1)/workers)));
        }
        let mut r=ac_range::<PACKED>(data,idx,0,total/workers);
        for h in handles {let b=h.join().unwrap();r.candidates+=b.candidates;r.hits+=b.hits;r.checksum=r.checksum.wrapping_add(b.checksum);}
        r
    })
}
fn main(){
    let a:Vec<String>=env::args().collect();assert_eq!(a.len(),7);
    let data=fs::read(&a[1]).unwrap();
    use std::io::Read;
    let mut raw=Vec::new();
    std::io::stdin().read_to_end(&mut raw).unwrap();

    let repeats:i32=a[3].parse().unwrap();let warm:i32=a[4].parse().unwrap();assert!(repeats>=1&&warm>=0);
    let workers:usize=a[5].parse().unwrap();assert!(workers>=1);
    let packed=a[6]=="packed";
    let ac=a[6]=="compact"||a[6]=="dense";
    assert!(ac||packed||a[6]=="flat");
    let start=Instant::now();
    let rk=(!ac).then(||Index::new(&raw,packed));
    let autom=ac.then(||AC::new(&raw,a[6]=="dense"));
    let build=start.elapsed().as_secs_f64();
    let size=if let Some(idx)=&autom{idx.size()}else{
        COUNT*(std::mem::size_of::<Record>()+4)+if packed{4*CAP+8*COUNT}else{12*CAP}
    };
    println!("index {} {}",build,size);
    for i in -warm..repeats {
        let t=Instant::now();
        let r=if let Some(idx)=&autom {
            if a[6]=="compact"{ac_scan::<true>(&data,idx,workers)}else{ac_scan::<false>(&data,idx,workers)}
        }else{
            let idx=rk.as_ref().unwrap();
            if packed{scan::<true>(&data,idx,workers)}else{scan::<false>(&data,idx,workers)}
        };
        let sec=t.elapsed().as_secs_f64();
        println!("{} {:.9} {} {} {}",if i<0 {"warmup"} else {"sample"},sec,r.candidates,r.hits,r.checksum);
    }
}
