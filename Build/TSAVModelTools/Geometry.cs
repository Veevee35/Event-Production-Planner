// Copyright TSAV. All Rights Reserved.
// Separate converter process keeps the vendor DLL and individual file failures outside UE.
// Only the binary triangle stream crosses into the game. Models never contain executable code.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
#if !PORTABLE_MODEL_TOOL
using System.Windows.Forms;
#endif

static partial class Converter {
    const int Limit = 500000;
    const int MaxBytes = 128 * 1024 * 1024;
    const uint Neutral = 0xffb6afa9;
    static BinaryWriter writer;
    static int count;
    static double Number(string s) {return double.Parse(s,NumberStyles.Float,CultureInfo.InvariantCulture);}
    static void Require(bool ok, string message="Invalid model data. Check the file format and export settings.") {
        if(!ok) throw new InvalidDataException(message);
    }
    static void CheckFile(string p) {Require(new FileInfo(p).Length<=MaxBytes,"Choose a model smaller than 128 MB.");}
    // Sidecars only from the model's directory or its subdirectories.
    static string Sidecar(string file,string name,string extension){
        var root = Path.GetDirectoryName(Path.GetFullPath(file))+Path.DirectorySeparatorChar;
        Require(!Path.IsPathRooted(name) && !name.Contains(":") && name.EndsWith(extension,StringComparison.OrdinalIgnoreCase),
            "Use local "+extension+" files next to the model or export a self-contained GLB.");
        var p=Path.GetFullPath(Path.Combine(root,name));
#if PORTABLE_MODEL_TOOL
        Require(p.StartsWith(root,StringComparison.Ordinal),"Keep referenced files in the model folder.");
        for(string part=p;part!=null && part.Length>=root.Length;part=Path.GetDirectoryName(part))
            Require((File.GetAttributes(part)&FileAttributes.ReparsePoint)==0,"Choose local sidecar files without symbolic links.");
#else
        Require(p.StartsWith(root,StringComparison.OrdinalIgnoreCase),"Keep referenced files in the model folder.");
#endif
        CheckFile(p);
        return p;
    }
    static uint Channel(double d) {return (uint)Math.Round(Math.Min(1,Math.Max(0,d))*255);}
    static uint RGB(double r,double g,double b){return Channel(r) | Channel(g)<<8 | Channel(b)<<16 | 0xff000000;}
    struct V {
        public double X,Y,Z;
        public V(double x,double y,double z){ X=x; Y=y; Z=z; }
        public V(double[] p,long i):this(p[3*i],p[3*i+1],p[3*i+2]){}
        public V(string[] fields):this(Number(fields[1]), Number(fields[2]), Number(fields[3])){}
        public V Transform(double[] m){
            double w=X*m[3]+Y*m[7]+Z*m[11]+m[15];
            return new V((X*m[0]+Y*m[4]+Z*m[8]+m[12])/w,(X*m[1]+Y*m[5]+Z*m[9]+m[13])/w,(X*m[2]+Y*m[6]+Z*m[10]+m[14])/w);
        }
        public void Write(){
            Require(Math.Max(Math.Max(Math.Abs(X),Math.Abs(Y)),Math.Abs(Z))<=1e10,"Recenter the model near the origin and check for invalid vertices.");
            writer.Write((float)X);writer.Write((float)Y);writer.Write((float)Z);
        }
    }
    static double[] Identity(){return new double[]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};}
    static double[] Multiply(double[] parent,double[] child){
        double[] result=new double[16];
        for(int c=0;c<4;c++)for(int r=0;r<4;r++)for(int k=0;k<4;k++)
            result[c*4+r]+=parent[k*4+r]*child[c*4+k];
        return result;
    }
    static void Triangle(V a,V b,V c,uint color) {
        Require(++count<=Limit,"Reduce the mesh to 500,000 triangles or fewer, then import it again.");
        a.Write();b.Write();c.Write();writer.Write(color);
    }
    static string[] Fields(string line){return line.Split((char[])null,StringSplitOptions.RemoveEmptyEntries);}
    static void Obj(string file) {
        List<V> points=new List<V>();
        Dictionary<string,uint> materials=new Dictionary<string,uint>();
        uint color=Neutral;
        foreach(string raw in File.ReadLines(file)){
            var line=raw.Split('#')[0].Trim();
            string[] f=Fields(line);
            if(f.Length==0)continue;
            if(f[0]=="v"){
                Require(points.Count<Limit*3);
                points.Add(new V(f));
            } else if(f[0]=="f"){
                V start=new V(),prev=new V();
                for(int i=1;i<f.Length;i++){
                    int index=int.Parse(f[i].Split('/')[0],CultureInfo.InvariantCulture);
                    V p=points[index<0?points.Count+index:index-1];
                    if(i==1)start=p;
                    if(i>=3)Triangle(start,prev,p,color);
                    prev=p;
                }
            } else if(f[0]=="mtllib"){
                try {
                    string name="";
                    foreach(var entry in File.ReadLines(Sidecar(file,line.Substring(6).Trim(),".mtl"))){
                        var t=Fields(entry);
                        if(t.Length>1 && t[0]=="newmtl")name=entry.Trim().Substring(6).Trim();
                        if(t.Length>=4 && t[0]=="Kd")materials[name]=RGB(Number(t[1]),Number(t[2]),Number(t[3]));
                    }
                } catch(IOException){} // Geometry can still be used without a material sidecar.
                catch(FormatException){}
                catch(InvalidDataException){}
            } else if(f[0]=="usemtl" && !materials.TryGetValue(line.Substring(6).Trim(),out color))color=Neutral;
        }
    }
    static V ReadVertex(BinaryReader r){return new V(r.ReadSingle(),r.ReadSingle(),r.ReadSingle());}
    static void Stl(string file){
        using(var r=new BinaryReader(File.OpenRead(file))){
            if(r.BaseStream.Length>=84){
                r.BaseStream.Position=80;
                uint n=r.ReadUInt32();
                if(84+50L*n==r.BaseStream.Length){
                    for(int i=0;i<n;i++){
                        ReadVertex(r);
                        Triangle(ReadVertex(r),ReadVertex(r),ReadVertex(r),Neutral);
                        r.ReadUInt16();
                    }
                    return;
                }
            }
        }
        V[] t=new V[3]; int j=0;
        foreach(var line in File.ReadLines(file)){
            var f=Fields(line);
            if(f.Length>=4 && f[0].Equals("vertex",StringComparison.OrdinalIgnoreCase)){
                t[j++]=new V(f);
                if(j==3){Triangle(t[0],t[1],t[2],Neutral); j=0;}
            }
        }
        Require(j==0);
    }
    [STAThread]
    static int Main(string[] args) {
        if(args.Length!=2)return 2;
        try {
            string file=args[0];
#if !PORTABLE_MODEL_TOOL
            if(file=="pick"){
                using(var choose=new OpenFileDialog()){
                    choose.Filter="3D models|*.skp;*.obj;*.stl;*.gltf;*.glb;*.fbx;*.ply;*.abc;*.blend;*.usd;*.usda;*.usdc;*.usdz|SketchUp|*.skp|Wavefront|*.obj|Stereolithography|*.stl|glTF|*.glb;*.gltf|Via Blender|*.fbx;*.ply;*.abc;*.blend;*.usd;*.usda;*.usdc;*.usdz";
                    choose.Title="Select a room or stage model";
                    choose.RestoreDirectory=true;
                    using(var anchor=new Form()){anchor.ShowInTaskbar=false;anchor.Opacity=0;anchor.TopMost=true;anchor.Show();
                        if(choose.ShowDialog(anchor)!=DialogResult.OK)return 3;}
                    file=choose.FileName;
                }
                File.WriteAllText(args[1]+".name",Path.GetFileNameWithoutExtension(file),Encoding.UTF8);
            }
#endif
            CheckFile(file);
            string ext=Path.GetExtension(file).ToLowerInvariant();
            switch(ext){
                case ".fbx":case ".ply":case ".blend":case ".abc":case ".usd":case ".usda":case ".usdc":case ".usdz":
                    return Blender(file,args[1]);
            }
            using(writer=new BinaryWriter(File.Open(args[1],FileMode.CreateNew,FileAccess.Write,FileShare.None))){
                writer.Write(0x314d5354);writer.Write(0);
                writer.Write(ext==".stl"?.1f:ext==".skp"?2.54f:ext==".glb"||ext==".gltf"?100f:1f);
                writer.Write(ext==".glb"||ext==".gltf"?1:0);
                switch(ext){
                    case ".obj":Obj(file);break;
                    case ".stl":Stl(file);break;
                    case ".glb":case ".gltf":Gltf(file,ext==".glb");break;
#if PORTABLE_MODEL_TOOL
                    default:Require(false,"Choose OBJ, STL, GLB or glTF. Export SketchUp files to GLB or OBJ first.");break;
#else
                    case ".skp":SketchUp(file);break;
                    default:Require(false,"Choose an SKP, OBJ, STL, GLB or glTF.");break;
#endif
                }
                Require(count>0,"No visible triangles found. Export the model as a mesh with faces.");
                writer.BaseStream.Position=4;writer.Write(count);
            }
            Console.WriteLine("{0} triangles",count);
            return 0;
        } catch(Exception ex) {
            Console.Error.WriteLine(ex is InvalidDataException?ex.Message:"Could not read 3D model. "+ex.Message);
            return 1;
        }
    }
}
