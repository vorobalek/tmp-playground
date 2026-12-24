#include <bit>
#include <numeric>
// BFS numbering makes each node's children contiguous in byte order.
struct AC {
    struct Node { U bits=0; int first=0,fail=0; };
    struct Range { int lo,hi,depth; };
    std::vector<Node> nodes;
    std::vector<int> table,head,next,len;
    std::array<int,256> map{};
    int rows=0,maxlen=0;
    int step(int s,int c) const {
        if(c==64)return 0;
        U b=U(1)<<c;
        while(s>=rows){
            const auto &n=nodes[s];
            if(n.bits&b)return n.first+std::popcount(n.bits&(b-1));
            s=n.fail;
        }
        return table[s*65+c];
    }
    AC(const std::vector<unsigned char>& raw,bool dense):next(COUNT),len(COUNT) {
        map.fill(64);
        std::string alphabet="-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz";
        for(int c=0;c<64;c++)map[alphabet[c]]=c;
        std::vector<int> ids(COUNT);
        std::iota(ids.begin(),ids.end(),0);
        auto ptr=[&](int i){return raw.data()+44*i+1;};
        size_t cap=1;
        for(int i:ids){
            len[i]=raw[44*i]; if(len[i]<16||len[i]>43)throw std::runtime_error("length");
            maxlen=std::max(maxlen,len[i]);cap+=len[i];
        }
        std::sort(ids.begin(),ids.end(),[&](int a,int b){return std::memcmp(ptr(a),ptr(b),43)<0;});
        std::vector<Range> q{{0,COUNT,0}};
        q.reserve(cap);nodes.reserve(cap);nodes.emplace_back();head.reserve(cap);
        table.reserve((dense?cap:65)*65);
        for(int s=0;s<int(q.size());s++){
            auto [i,end,d]=q[s];
            int f=nodes[s].fail;
            int h=s?head[f]:-1;
            while(i<end&&len[ids[i]]==d){int id=ids[i++];next[id]=h;h=id;}
            head.push_back(h);
            bool row=dense||d<2;
            if(row){
                rows++;table.resize(rows*65);
                if(s)std::copy_n(table.data()+65*f,65,table.data()+65*s);
            }
            nodes[s].first=int(q.size());
            while(i<end){
                int start=i;auto ch=ptr(ids[i])[d];
                while(i<end&&ptr(ids[i])[d]==ch)i++;
                int c=map[ch];if(c==64)throw std::runtime_error("alphabet");
                int child=int(q.size()),fail=s?step(f,c):0;
                nodes[s].bits|=U(1)<<c;
                if(row)table[65*s+c]=child;
                q.push_back({start,i,d+1});nodes.push_back({0,0,fail});
            }
        }
        if(dense)std::vector<Node>().swap(nodes);
    }
    size_t size()const{return 1024+16*nodes.size()+4*(table.size()+head.size()+2*COUNT);}
};
template<bool Packed>
Result ac_range(const std::vector<unsigned char>& data,const AC& idx,size_t begin,size_t end){
    Result r;
    int s=0;
    size_t stop=std::min(data.size(),end+idx.maxlen-1);
    for(size_t i=begin;i<stop;i++){
        int c=idx.map[data[i]];
        s=Packed?idx.step(s,c):idx.table[s*65+c];
        for(int id=idx.head[s];id>=0;id=idx.next[id]){
            size_t pos=i+1-idx.len[id];
            if(pos<end){r.hits++;r.checksum+=pos*1000003+id;}
        }
    }
    return r;
}
