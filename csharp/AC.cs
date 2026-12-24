using System.Numerics;
using System.Runtime.CompilerServices;
static partial class Program {
    sealed class AC {
        public struct Node { public ulong Bits; public int First,Fail; }
        public Node[] Nodes;
        public int[] Table,Head,Next=new int[Count],Len=new int[Count],Map=new int[256];
        public int Rows,States,MaxLen;
        public int Size => 1024+16*(Nodes.Length==0?0:States)+4*(Rows*65+States+2*Count);
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public int Step(int s,int c){
            if(c==64)return 0;
            ulong b=1UL<<c;
            while(s>=Rows){
                ref var n=ref Nodes[s];
                if((n.Bits&b)!=0)return n.First+BitOperations.PopCount(n.Bits&(b-1));
                s=n.Fail;
            }
            return Table[s*65+c];
        }
        public AC(byte[] raw,bool dense){
            Array.Fill(Map,64);
            const string alphabet="-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz";
            for(int c=0;c<64;c++)Map[alphabet[c]]=c;
            int cap=1;
            var ids=new int[Count];
            for(int i=0;i<Count;i++){
                ids[i]=i;Len[i]=raw[44*i];
                if(Len[i]<16||Len[i]>43)throw new ArgumentException();
                MaxLen=Math.Max(MaxLen,Len[i]);cap+=Len[i];
            }
            Array.Sort(ids,(a,b)=>raw.AsSpan(44*a+1,43).SequenceCompareTo(raw.AsSpan(44*b+1,43)));
            var q=new (int,int,int)[cap];
            Nodes=new Node[cap];Head=new int[cap];Table=new int[(dense?cap:65)*65];
            q[0]=(0,Count,0);States=1;
            for(int s=0;s<States;s++){
                var (i,end,d)=q[s];
                int f=Nodes[s].Fail,h=s==0?-1:Head[f];
                while(i<end&&Len[ids[i]]==d){int id=ids[i++];Next[id]=h;h=id;}
                Head[s]=h;
                bool row=dense||d<2;
                if(row){
                    Rows++;
                    if(s!=0)Array.Copy(Table,65*f,Table,65*s,65);
                }
                Nodes[s].First=States;
                while(i<end){
                    int start=i;byte ch=raw[44*ids[i]+1+d];
                    while(i<end&&raw[44*ids[i]+1+d]==ch)i++;
                    int c=Map[ch];if(c==64)throw new ArgumentException();
                    Nodes[States].Fail=s==0?0:Step(f,c);
                    Nodes[s].Bits|=1UL<<c;
                    if(row)Table[65*s+c]=States;
                    q[States++]=(start,i,d+1);
                }
            }
            if(dense)Nodes=Array.Empty<Node>();
        }
    }
    static Result AcRange<T>(byte[] data,AC idx,int begin,int end) where T:struct {
        Result r=new();
        int s=0,stop=Math.Min(data.Length,end+idx.MaxLen-1);
        for(int i=begin;i<stop;i++){
            int c=idx.Map[data[i]];
            s=typeof(T)==typeof(PackedLayout)?idx.Step(s,c):idx.Table[s*65+c];
            for(int id=idx.Head[s];id>=0;id=idx.Next[id]){
                int pos=i+1-idx.Len[id];
                if(pos<end){r.Hits++;r.Checksum+=(ulong)pos*1000003+(ulong)id;}
            }
        }
        return r;
    }
}
