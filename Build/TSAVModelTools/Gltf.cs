// Copyright TSAV. All Rights Reserved.
// glTF 2 geometry import for static event scenery. Only the active scene is traversed.
using System;
using System.Globalization;
using System.IO;
using System.Text;
#if PORTABLE_MODEL_TOOL
using System.Text.Json;
#else
using System.Web.Script.Serialization;
#endif
using Json=System.Collections.Generic.Dictionary<string,object>;
static partial class Converter {
    static Json doc;
#if PORTABLE_MODEL_TOOL
    static int visited;
    // Preserve the integer node indices and object arrays expected by the common reader.
    static object Value(JsonElement element) {
        switch(element.ValueKind){
            case JsonValueKind.Object:
                Json result=new Json();
                foreach(var property in element.EnumerateObject())result.Add(property.Name,Value(property.Value));
                return result;
            case JsonValueKind.Array:
                object[] list=new object[element.GetArrayLength()];
                int i=0;
                foreach(var item in element.EnumerateArray())list[i++]=Value(item);
                return list;
            case JsonValueKind.Number:
                if(element.TryGetInt32(out int n))return n;
                return element.GetDouble();
            case JsonValueKind.String:return element.GetString();
            case JsonValueKind.True:return true;
            case JsonValueKind.False:return false;
            default:return null;
        }
    }
#endif
    static byte[][] data;
    static int Integer(Json node,string key,int fallback=-1) {
        return node.ContainsKey(key)?Convert.ToInt32(node[key],CultureInfo.InvariantCulture):fallback;
    }
    static object[] ListOf(Json node,string key) {
        return node.ContainsKey(key)?(object[])node[key]:new object[0];
    }
    static Json Entry(string key,int index) {return (Json)ListOf(doc,key)[index];}
    static double[] Numbers(Json node,string key,params double[] fallback) {
        if(!node.ContainsKey(key))return fallback;
        object[] list=ListOf(node,key); Require(list.Length==fallback.Length);
        return Array.ConvertAll(list,v=>Convert.ToDouble(v,CultureInfo.InvariantCulture));
    }
    static double[] Local(Json node){
        if(node.ContainsKey("matrix"))return Numbers(node,"matrix",Identity());
        double[] q=Numbers(node,"rotation",0,0,0,1),s=Numbers(node,"scale",1,1,1),t=Numbers(node,"translation",0,0,0);
        double x=q[0],y=q[1],z=q[2],w=q[3];
        return new double[]{
            (1-2*y*y-2*z*z)*s[0],2*(x*y+z*w)*s[0],2*(x*z-y*w)*s[0],0,
            2*(x*y-z*w)*s[1],(1-2*x*x-2*z*z)*s[1],2*(y*z+x*w)*s[1],0,
            2*(x*z+y*w)*s[2],2*(y*z-x*w)*s[2],(1-2*x*x-2*y*y)*s[2],0,
            t[0],t[1],t[2],1
        };
    }
    struct Accessor {
        byte[] bytes;
        int start,stride,component;
        public int N;
        public Accessor(int id,bool indices){
            Json accessor=Entry("accessors",id);
            Require(!accessor.ContainsKey("sparse") && accessor.ContainsKey("bufferView"),"Export glTF with uncompressed mesh data and no sparse accessors.");
            Json view=Entry("bufferViews",Integer(accessor,"bufferView"));
            bytes=data[Integer(view,"buffer")];
            component=Integer(accessor,"componentType");
            N=Integer(accessor,"count");
            Require(N>=0 && N<=3*Limit,"Export a mesh with at most 500,000 triangles.");
            Require(indices?((string)accessor["type"]=="SCALAR" && (component==5121 || component==5123 || component==5125)):
                ((string)accessor["type"]=="VEC3" && component==5126),"Export uncompressed glTF with float vertex positions.");
            int size=indices?(component==5121?1:component==5123?2:4):12;
            int offset=Integer(accessor,"byteOffset",0),baseOffset=Integer(view,"byteOffset",0),length=Integer(view,"byteLength");
            stride=Integer(view,"byteStride",size);
            Require(stride>=size && offset>=0 && baseOffset>=0 && (long)baseOffset+length<=bytes.Length && offset+(N-1L)*stride+size<=length);
            start=baseOffset+offset;
        }
        public V Vertex(int i){
            Require(i>=0 && i<N);
            int pos=start+i*stride;
            return new V(BitConverter.ToSingle(bytes,pos),BitConverter.ToSingle(bytes,pos+4),BitConverter.ToSingle(bytes,pos+8));
        }
        public int Index(int i){
            int pos=start+i*stride;
            return component==5121?bytes[pos]:component==5123?BitConverter.ToUInt16(bytes,pos):BitConverter.ToInt32(bytes,pos);
        }
    }
    static void Primitive(Json primitive,double[] matrix) {
        int mode=Integer(primitive,"mode",4);
        if(mode<4 || mode>6)return;
        int mat=Integer(primitive,"material");
        uint color=Neutral;
        if(mat>=0){
            Json material=Entry("materials",mat);
            if(material.ContainsKey("pbrMetallicRoughness")){
                var pbr=(Json)material["pbrMetallicRoughness"];
                var rgb=Numbers(pbr,"baseColorFactor",1,1,1,1);
                color=RGB(Math.Pow(rgb[0],1/2.2),Math.Pow(rgb[1],1/2.2),Math.Pow(rgb[2],1/2.2));
            }
        }
        Accessor v=new Accessor(Integer((Json)primitive["attributes"],"POSITION"),false);
        bool indexed=primitive.ContainsKey("indices");
        Accessor ix=indexed?new Accessor(Integer(primitive,"indices"),true):default(Accessor);
        int n=indexed?ix.N:v.N;
        Require(mode!=4 || n%3==0);
        V a=new V(),b=new V();
        for(int j=0;j<n;j++){
            V c=v.Vertex(indexed?ix.Index(j):j).Transform(matrix);
            if(j==0 || (mode==4 && j%3==0)){a=c;continue;}
            if(j==1 || (mode==4 && j%3==1)){b=c;continue;}
            if(mode==5 && j%2==1)Triangle(b,a,c,color);
            else Triangle(a,b,c,color);
            if(mode==5)a=b;
            b=c;
        }
    }
    static void Node(int id,double[] parent,int depth){
        Require(depth<128 && ++visited<100000,"Check the hierarchy for loops or too many objects.");
        Json node=Entry("nodes",id);
        double[] matrix=Multiply(parent,Local(node));
        if(node.ContainsKey("mesh")){
            foreach(Json primitive in ListOf(Entry("meshes",Integer(node,"mesh")),"primitives"))Primitive(primitive,matrix);
        }
        foreach(int child in ListOf(node,"children"))Node(child,matrix,depth+1);
    }
    static void Gltf(string path,bool binary){
        string json;
        byte[] embedded=null;
        if(binary){
            using(BinaryReader r=new BinaryReader(File.OpenRead(path))){
                Require(r.ReadUInt32()==0x46546c67 && r.ReadUInt32()==2 && r.ReadUInt32()==r.BaseStream.Length);
                int length=r.ReadInt32();
                Require(length>0 && length<=MaxBytes && r.ReadUInt32()==0x4e4f534a);
                json=Encoding.UTF8.GetString(r.ReadBytes(length));
                while(r.BaseStream.Position<r.BaseStream.Length){
                    length=r.ReadInt32();uint tag=r.ReadUInt32();
                    Require(length>=0 && length<=MaxBytes && length+r.BaseStream.Position<=r.BaseStream.Length);
                    if(tag==0x004e4942)embedded=r.ReadBytes(length);else r.BaseStream.Position+=length;
                }
            }
        } else json=File.ReadAllText(path);
#if PORTABLE_MODEL_TOOL
        using(var document=JsonDocument.Parse(json,new JsonDocumentOptions{MaxDepth=128}))
            doc=(Json)Value(document.RootElement);
#else
        doc=(Json)new JavaScriptSerializer {MaxJsonLength=MaxBytes,RecursionLimit=128}.DeserializeObject(json);
#endif
        foreach(string extension in ListOf(doc,"extensionsRequired")){
            Require(extension!="KHR_draco_mesh_compression" && extension!="EXT_meshopt_compression" && extension!="EXT_mesh_gpu_instancing",
                "Bake instances and turn off Draco or meshopt compression before exporting glTF.");
        }
        object[] buffers=ListOf(doc,"buffers");data=new byte[buffers.Length][];
        long total=0;
        for(int i=0;i<buffers.Length;i++){
            var buffer=(Json)buffers[i];
            string uri=buffer.ContainsKey("uri")?(string)buffer["uri"]:null;
            if(uri==null)data[i]=embedded;
            else if(uri.StartsWith("data:")){
                int offset=uri.IndexOf(";base64,",StringComparison.OrdinalIgnoreCase);
                Require(offset>=0);
                data[i]=Convert.FromBase64String(uri.Substring(offset+8));
            } else data[i]=File.ReadAllBytes(Sidecar(path,Uri.UnescapeDataString(uri),".bin"));
            Require(data[i]!=null && data[i].Length>=Integer(buffer,"byteLength"));
            total+=data[i].Length;Require(total<=MaxBytes,"Reduce the combined buffer size to 128 MB.");
        }
        if(doc.ContainsKey("scenes")){
            foreach(int root in ListOf(Entry("scenes",Integer(doc,"scene",0)),"nodes"))Node(root,Identity(),0);
        } else {
            object[] nodes=ListOf(doc,"nodes");bool[] childNode=new bool[nodes.Length];
            foreach(Json node in nodes)foreach(int child in ListOf(node,"children"))childNode[child]=true;
            for(int i=0;i<nodes.Length;i++)if(!childNode[i])Node(i,Identity(),0);
        }
    }
}
