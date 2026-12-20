// Copyright TSAV. All Rights Reserved.
// Uses the 64-bit SketchUp C API supplied by a local SketchUp installation.
// No vendor binaries are bundled. SU*Ref is a single pointer. size_t is 64-bit.
using System;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;
static partial class Converter {
    const string SU="SketchUpAPI.dll";
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern bool SetDllDirectory(string dir);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern IntPtr LoadLibrary(string file);
    [DllImport(SU)] static extern void SUInitialize();
    [DllImport(SU)] static extern void SUTerminate();
    [DllImport(SU)] static extern int SUModelCreateFromFile(ref IntPtr model,byte[] path);
    [DllImport(SU)] static extern int SUModelRelease(ref IntPtr model);
    [DllImport(SU)] static extern int SUModelGetEntities(IntPtr model,ref IntPtr entities);
    [DllImport(SU)] static extern int SUEntitiesGetNumFaces(IntPtr entities,out long n);
    [DllImport(SU)] static extern int SUEntitiesGetNumGroups(IntPtr entities,out long n);
    [DllImport(SU)] static extern int SUEntitiesGetNumInstances(IntPtr entities,out long n);
    [DllImport(SU)] static extern int SUEntitiesGetFaces(IntPtr entities,long n,[Out]IntPtr[] list,out long actual);
    [DllImport(SU)] static extern int SUEntitiesGetGroups(IntPtr entities,long n,[Out]IntPtr[] list,out long actual);
    [DllImport(SU)] static extern int SUEntitiesGetInstances(IntPtr entities,long n,[Out]IntPtr[] list,out long actual);
    [DllImport(SU)] static extern int SUGroupGetEntities(IntPtr group,ref IntPtr entities);
    [DllImport(SU)] static extern int SUGroupGetTransform(IntPtr group,[Out]double[] m);
    [DllImport(SU)] static extern int SUComponentInstanceGetDefinition(IntPtr instance,ref IntPtr definition);
    [DllImport(SU)] static extern int SUComponentDefinitionGetEntities(IntPtr definition,ref IntPtr entities);
    [DllImport(SU)] static extern int SUComponentInstanceGetTransform(IntPtr instance,[Out]double[] m);
    [DllImport(SU)] static extern IntPtr SUFaceToDrawingElement(IntPtr face);
    [DllImport(SU)] static extern IntPtr SUGroupToDrawingElement(IntPtr group);
    [DllImport(SU)] static extern IntPtr SUComponentInstanceToDrawingElement(IntPtr instance);
    [DllImport(SU)] static extern int SUDrawingElementGetHidden(IntPtr element,out byte hidden);
    [DllImport(SU)] static extern int SUDrawingElementGetLayer(IntPtr element,ref IntPtr layer);
    [DllImport(SU)] static extern int SULayerGetVisibility(IntPtr layer,out byte visible);
    [DllImport(SU)] static extern int SUDrawingElementGetMaterial(IntPtr element,ref IntPtr material);
    [DllImport(SU)] static extern int SUFaceGetFrontMaterial(IntPtr face,ref IntPtr material);
    [DllImport(SU)] static extern int SUMaterialGetColor(IntPtr material,out uint color);
    [DllImport(SU)] static extern int SUMeshHelperCreate(ref IntPtr helper,IntPtr face);
    [DllImport(SU)] static extern int SUMeshHelperRelease(ref IntPtr helper);
    [DllImport(SU)] static extern int SUMeshHelperGetNumVertices(IntPtr helper,out long n);
    [DllImport(SU)] static extern int SUMeshHelperGetNumTriangles(IntPtr helper,out long n);
    [DllImport(SU)] static extern int SUMeshHelperGetVertices(IntPtr helper,long n,[Out]double[] coordinates,out long actual);
    [DllImport(SU)] static extern int SUMeshHelperGetVertexIndices(IntPtr helper,long n,[Out]long[] indices,out long actual);
    static void Success(int code){Require(code==0,"SketchUp could not read this geometry (code "+code+"). Try exporting as OBJ or GLB.");}
    static bool Visible(IntPtr item){
        byte flag;
        if(SUDrawingElementGetHidden(item,out flag)==0 && flag!=0)return false;
        IntPtr layer=IntPtr.Zero;
        return SUDrawingElementGetLayer(item,ref layer)!=0 || SULayerGetVisibility(layer,out flag)!=0 || flag!=0;
    }
    static uint Paint(IntPtr item,bool face,uint inherited){
        IntPtr material=IntPtr.Zero;
        uint color;
        int status=face?SUFaceGetFrontMaterial(item,ref material):SUDrawingElementGetMaterial(item,ref material);
        if(status==0 && SUMaterialGetColor(material,out color)==0)return color|0xff000000;
        return inherited;
    }
    static void Face(IntPtr face,double[] m,uint paint){
        if(!Visible(SUFaceToDrawingElement(face)))return;
        IntPtr helper=IntPtr.Zero;
        Success(SUMeshHelperCreate(ref helper,face));
        try {
            long nv,nt,actual;
            Success(SUMeshHelperGetNumVertices(helper,out nv));
            Success(SUMeshHelperGetNumTriangles(helper,out nt));
            if(nt==0 || nv==0)return;
            Require(nv<=Limit*3 && nt<=Limit);
            double[] xyz=new double[nv*3]; long[] ids=new long[nt*3];
            Success(SUMeshHelperGetVertices(helper,nv,xyz,out actual));Require(nv==actual);
            Success(SUMeshHelperGetVertexIndices(helper,ids.Length,ids,out actual));Require(actual==ids.Length);
            uint color=Paint(face,true,paint);
            for(int i=0;i<ids.Length;i+=3)
                Triangle(new V(xyz,ids[i]).Transform(m),new V(xyz,ids[i+1]).Transform(m),new V(xyz,ids[i+2]).Transform(m),color);
        }finally{SUMeshHelperRelease(ref helper);}
    }
    static int visited;
    static void Entities(IntPtr entities,double[] parent,int depth,uint paint){
        Require(depth<128 && ++visited<100000);
        for(int k=0;k<3;k++){
            long n,actual;
            Success(k==0?SUEntitiesGetNumFaces(entities,out n):k==1?SUEntitiesGetNumGroups(entities,out n):SUEntitiesGetNumInstances(entities,out n));
            if(n==0)continue;
            Require(n<=Limit,"Reduce the mesh to 500,000 triangles before importing.");
            IntPtr[] items=new IntPtr[n];
            Success(k==0?SUEntitiesGetFaces(entities,n,items,out actual):k==1?SUEntitiesGetGroups(entities,n,items,out actual):SUEntitiesGetInstances(entities,n,items,out actual));
            Require(actual==n);
            foreach(IntPtr item in items){
                if(k==0){Face(item,parent,paint);continue;}
                IntPtr drawing=k==1?SUGroupToDrawingElement(item):SUComponentInstanceToDrawingElement(item);
                if(!Visible(drawing))continue;
                IntPtr sub=IntPtr.Zero;
                double[] local=new double[16];
                if(k==1){
                    Success(SUGroupGetEntities(item,ref sub));
                    Success(SUGroupGetTransform(item,local));
                } else {
                    IntPtr definition=IntPtr.Zero;
                    Success(SUComponentInstanceGetDefinition(item,ref definition));
                    Success(SUComponentDefinitionGetEntities(definition,ref sub));
                    Success(SUComponentInstanceGetTransform(item,local));
                }
                Entities(sub,Multiply(parent,local),depth+1,Paint(drawing,false,paint));
            }
        }
    }
    static void SketchUp(string path){
        var root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"SketchUp");
        bool loaded=false;
        if(Directory.Exists(root)){
            string[] dirs=Directory.GetDirectories(root,"SketchUp 20??");
            Array.Sort(dirs,StringComparer.OrdinalIgnoreCase);Array.Reverse(dirs);
            foreach(var dir in dirs){
                string lib=Path.Combine(dir,SU);
                if(File.Exists(lib) && SetDllDirectory(dir) && LoadLibrary(lib)!=IntPtr.Zero){
                    loaded=true;break;
                }
            }
        }
        Require(loaded,"SKP needs SketchUp for Windows installed under Program Files. You can also export a GLB or OBJ from SketchUp.");
        SUInitialize();
        IntPtr model=IntPtr.Zero;
        try {
            int result=SUModelCreateFromFile(ref model,Encoding.UTF8.GetBytes(Path.GetFullPath(path)+"\0"));
            Require(result==0,"SketchUp could not open this SKP. Try saving with your installed version or exporting to GLB.");
            IntPtr entities=IntPtr.Zero;
            Success(SUModelGetEntities(model,ref entities));
            Entities(entities,Identity(),0,Neutral);
        }finally{
            if(model!=IntPtr.Zero)SUModelRelease(ref model);
            SUTerminate();
        }
    }
}
