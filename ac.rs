#[derive(Default,Clone,Copy)]
struct Node { bits:u64, first:u32, fail:u32 }
struct AC {
    nodes:Vec<Node>, table:Vec<u32>, head:Vec<i32>, next:Vec<i32>, len:Vec<u32>,
    map:[u32;256],rows:usize,maxlen:usize,
}
impl AC {
    #[inline(always)]
    fn step(&self,mut s:usize,c:usize)->usize{
        if c==64{return 0}
        let b=1u64<<c;
        while s>=self.rows {
            let n=self.nodes[s];
            if n.bits&b!=0{return (n.first+(n.bits&(b-1)).count_ones()) as usize}
            s=n.fail as usize;
        }
        self.table[s*65+c] as usize
    }
    fn new(raw:&[u8],dense:bool)->Self{
        assert_eq!(raw.len(),COUNT*44);
        let mut map=[64u32;256];
        for (c,&ch) in b"-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz".iter().enumerate(){map[ch as usize]=c as u32;}
        let len:Vec<u32>=raw.chunks_exact(44).map(|p|p[0] as u32).collect();
        assert!(len.iter().all(|v|(16..=43).contains(v)));
        let maxlen=*len.iter().max().unwrap() as usize;
        let cap=1+len.iter().sum::<u32>() as usize;
        let mut ids:Vec<usize>=(0..COUNT).collect();
        ids.sort_unstable_by_key(|&i|&raw[i*44+1..i*44+44]);
        let mut a=Self{nodes:Vec::with_capacity(cap),table:Vec::with_capacity(if dense{cap*65}else{65*65}),
            head:Vec::with_capacity(cap),next:vec![0;COUNT],len,map,rows:0,maxlen};
        let mut q=Vec::with_capacity(cap);
        q.push((0,COUNT,0));a.nodes.push(Node::default());
        let mut s=0;
        while s<q.len(){
            let (mut i,end,d)=q[s];
            let f=a.nodes[s].fail as usize;
            let mut h=if s==0{-1}else{a.head[f]};
            while i<end && a.len[ids[i]] as usize==d {
                let id=ids[i];i+=1;a.next[id]=h;h=id as i32;
            }
            a.head.push(h);
            let row=dense||d<2;
            if row {
                a.rows+=1;a.table.resize(a.rows*65,0);
                if s!=0{a.table.copy_within(f*65..f*65+65,s*65);}
            }
            a.nodes[s].first=q.len() as u32;
            while i<end {
                let start=i;let ch=raw[ids[i]*44+1+d];
                while i<end&&raw[ids[i]*44+1+d]==ch{i+=1;}
                let c=a.map[ch as usize] as usize;assert!(c<64);
                let fail=if s==0{0}else{a.step(f,c) as u32};
                a.nodes[s].bits|=1u64<<c;
                if row{a.table[s*65+c]=q.len() as u32;}
                q.push((start,i,d+1));a.nodes.push(Node{bits:0,first:0,fail});
            }
            s+=1;
        }
        if dense{a.nodes=Vec::new();}
        a
    }
    fn size(&self)->usize{1024+16*self.nodes.len()+4*(self.table.len()+self.head.len()+2*COUNT)}
}
fn ac_range<const PACKED:bool>(data:&[u8],idx:&AC,begin:usize,end:usize)->Result{
    let mut r=Result::default();
    let mut s=0usize;
    let stop=data.len().min(end+idx.maxlen-1);
    for (i,&ch) in data.iter().enumerate().take(stop).skip(begin){
        let c=idx.map[ch as usize] as usize;
        s=if PACKED{idx.step(s,c)}else{idx.table[s*65+c] as usize};
        let mut id=idx.head[s];
        while id>=0 {
            let k=id as usize;
            let pos=i+1-idx.len[k] as usize;
            if pos<end{r.hits+=1;r.checksum=r.checksum.wrapping_add((pos*1000003+k) as u64);}
            id=idx.next[k];
        }
    }
    r
}
