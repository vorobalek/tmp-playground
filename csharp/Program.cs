using System.Buffers.Binary;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Text;

static class Program {
    const int W=16, Count=10000, Cap=32768;
    const ulong B=131;
    static readonly byte[] Key=Encoding.ASCII.GetBytes("benchmark-only-hmac-key-v1");
    readonly record struct Record(int Length,byte[] Mac);
    struct Result {public ulong Candidates,Hits,Checksum;}
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    static ulong Mix(ulong x) {
        unchecked {
            x^=x>>30; x*=0xbf58476d1ce4e5b9UL;
            x^=x>>27; x*=0x94d049bb133111ebUL;
            return x^(x>>31);
        }
    }
    sealed class Index {
        public readonly ulong[] Keys=new ulong[Cap];
        public readonly int[] Heads=new int[Cap], Next=new int[Count];
        public readonly Record[] Records=new Record[Count];
        public readonly uint[] Slots=new uint[Cap];
        public readonly ulong[] Anchors=new ulong[Count];
        public readonly int[] PackedNext=new int[Count];
        public Index(byte[] raw) {
            if(raw.Length!=Count*44) throw new ArgumentException("index size");
            Array.Fill(Heads,-1);Array.Fill(Next,-1);
            for(int i=0;i<Count;i++) {
                var p=raw.AsSpan(i*44,44);
                ulong anchor=BinaryPrimitives.ReadUInt64LittleEndian(p);
                int length=checked((int)BinaryPrimitives.ReadUInt32LittleEndian(p[8..]));
                if(length<W) throw new ArgumentException("invalid length");
                Records[i]=new(length,p[12..].ToArray());
                int k=(int)(Mix(anchor)&(Cap-1));
                while(Heads[k]!=-1&&Keys[k]!=anchor)k=(k+1)&(Cap-1);
                Keys[k]=anchor;Next[i]=Heads[k];Heads[k]=i;
                Anchors[i]=anchor;ulong m=Mix(anchor);uint tag=(uint)(m>>48);
                k=(int)(m&(Cap-1));uint slot=Slots[k];
                while(slot!=0 && ((slot>>16)!=tag || Anchors[(int)(slot&65535)-1]!=anchor)) {
                    k=(k+1)&(Cap-1);slot=Slots[k];
                }
                PackedNext[i]=(int)(slot&65535)-1;Slots[k]=(tag<<16)|(uint)(i+1);
            }
        }
    }
    struct FlatLayout {}
    struct PackedLayout {}
    static unsafe Result ScanRange<T>(byte[] data,Index idx,int begin,int end) where T:struct {
        Result r=new();
        if(begin==end)return r;
        ulong h=0,power=1;
        unchecked {
            for(int i=1;i<W;i++)power*=B;
            for(int i=0;i<W;i++)h=h*B+data[begin+i];
            Span<byte> mac=stackalloc byte[32];
            fixed(byte* d=data)fixed(ulong* keys=idx.Keys)fixed(int* heads=idx.Heads)fixed(uint* slots=idx.Slots)fixed(ulong* anchors=idx.Anchors) {
                int last=end-1;
                int[] next=typeof(T)==typeof(PackedLayout)?idx.PackedNext:idx.Next;
                for(int i=begin;;i++) {
                    ulong m=Mix(h);int k=(int)(m&(Cap-1));
                    int id;
                    if(typeof(T)==typeof(PackedLayout)) {
                        uint tag=(uint)(m>>48),slot=slots[k];
                        while(slot!=0 && (slot>>16!=tag || anchors[(int)(slot&65535)-1]!=h)) {
                            k=(k+1)&(Cap-1);slot=slots[k];
                        }
                        id=(int)(slot&65535)-1;
                    } else {
                        id=heads[k];
                        while(id!=-1&&keys[k]!=h){k=(k+1)&(Cap-1);id=heads[k];}
                    }
                    for(;id!=-1;id=next[id]) {
                        Record rec=idx.Records[id];
                        if(rec.Length>data.Length-i)continue;
                        r.Candidates++;
                        HMACSHA256.HashData(Key,new ReadOnlySpan<byte>(d+i,rec.Length),mac);
                        if(CryptographicOperations.FixedTimeEquals(mac,rec.Mac)){
                            r.Hits++;r.Checksum+=(ulong)i*1000003UL+(ulong)id;
                        }
                    }
                    if(i==last)break;
                    h=(h-(ulong)d[i]*power)*B+d[i+W];
                }
            }
        }
        return r;
    }
    static Result Scan<T>(byte[] data,Index idx,int workers) where T:struct {
        if(data.Length<W)return new();
        int total=data.Length-W+1;
        if(workers==1)return ScanRange<T>(data,idx,0,total);
        var results=new Result[workers];var threads=new Thread[workers-1];
        void Work(int w) => results[w]=ScanRange<T>(data,idx,(int)((long)total*w/workers),(int)((long)total*(w+1)/workers));
        for(int w=1;w<workers;w++) {int wi=w;threads[w-1]=new Thread(()=>Work(wi));threads[w-1].Start();}
        Work(0);foreach(var thread in threads)thread.Join();
        Result sum=new();
        foreach(var r in results)unchecked{sum.Candidates+=r.Candidates;sum.Hits+=r.Hits;sum.Checksum+=r.Checksum;}
        return sum;
    }
    static int Main(string[] args) {
        if(args.Length!=6)return 2;
        var data=File.ReadAllBytes(args[0]);
        var idx=new Index(File.ReadAllBytes(args[1]));
        int repeats=int.Parse(args[2]),warm=int.Parse(args[3]);
        int workers=int.Parse(args[4]);bool packed=args[5]=="packed";
        if(repeats<1||warm<0||workers<1||(!packed&&args[5]!="flat"))return 2;
        for(int i=-warm;i<repeats;i++){
            long start=Stopwatch.GetTimestamp();
            Result r=packed?Scan<PackedLayout>(data,idx,workers):Scan<FlatLayout>(data,idx,workers);
            double sec=Stopwatch.GetElapsedTime(start).TotalSeconds;
            Console.WriteLine(FormattableString.Invariant($"{(i<0?"warmup":"sample")} {sec:F9} {r.Candidates} {r.Hits} {r.Checksum}"));
        }
        return 0;
    }
}
