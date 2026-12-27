// A private, user-selected, portable production. No implicit crawl of local paths.
using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Text;
using System.Linq;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Windows.Forms;

static class PlannerPackage {
    const string Title="Event Production Planner | Portable production";
    const string Index="Manifest.json";
    const string Booking="Booking.json";
    static readonly JavaScriptSerializer Json=new JavaScriptSerializer { MaxJsonLength=48000000, RecursionLimit=192 };
    static readonly StringComparer Ignore=StringComparer.OrdinalIgnoreCase;
    static readonly HashSet<string> Allowed=new HashSet<string>(("tsav tsavmodel gltf glb bin fbx obj mtl skp stl uasset umap usd usda usdc usdz abc dxf dwg ifc xyz pts ply las e57 png bmp jpg jpeg webp gif tga tif tiff exr hdr svg avif mp4 mov mpg mpeg mxf webm mkv avi m4v wav flac aif aiff m4a mp3 ogg mid midi srt vtt ttf otf woff woff2 pdf docx xlsx pptx csv tsv txt md rtf json xml ics html mvr gdtf ies ldt cube").Split(' '),Ignore);

    static void Check(bool pass,string message){if(!pass)throw new InvalidDataException(message);}
    static void Safe(string path) {
        Check(path.Length>0 && path.Length<512 && !path.Contains("\\") && !Path.IsPathRooted(path),"Non-relative entry.");
        foreach(string part in path.Split('/')) {
            Check(part.Length>0 && part.Length<240 && !part.EndsWith(" ") && !part.EndsWith(".") &&
                part.IndexOfAny(Path.GetInvalidFileNameChars())<0 &&
                !Regex.IsMatch(part,@"^(CON|AUX|PRN|NUL|COM[0-9¹²³]|LPT[0-9¹²³])\s*(\.|$)",RegexOptions.IgnoreCase),
                "Unsupported path: "+path);
        }
        Check(Allowed.Contains(Path.GetExtension(path).TrimStart('.')),"Unsupported file. Use a dedicated assets folder without credentials, installers or other private files. "+path);
    }

    // Detect accidental corruption on disk, including changes to an individual asset.
    static string Copy(Stream source, Stream target,long size) {
        byte[] block=new byte[262144];
        using(var hash=SHA256.Create()) {
            long remaining=size;int n;
            while((n=source.Read(block,0,block.Length))>0) {
                remaining-=n;
                Check(remaining>=0,"File exceeds declared size.");
                hash.TransformBlock(block,0,n,block,0);
                if(target!=null)target.Write(block,0,n);
            }
            Check(remaining==0,"Incomplete file.");
            hash.TransformFinalBlock(block,0,0);
            return BitConverter.ToString(hash.Hash).Replace("-","");
        }
    }

    static void AddTree(Dictionary<string,string> files,string dir,string prefix) {
        Check((File.GetAttributes(dir)&FileAttributes.ReparsePoint)==0,"Remove linked folders first.");
        foreach(var f in Directory.EnumerateFileSystemEntries(dir)) {
            var attrs=File.GetAttributes(f);
            var item=prefix+"/"+Path.GetFileName(f);
            Check((attrs&(FileAttributes.Hidden|FileAttributes.System|FileAttributes.ReparsePoint))==0,"Move hidden or linked content outside the assets folder. "+item);
            if((attrs&FileAttributes.Directory)!=0) AddTree(files,f,item);
            else {Safe(item);files.Add(item,f);}
        }
    }
    static Dictionary<string,string> ListFiles(string booking,string room,string assets){
        Check(File.Exists(booking) && File.Exists(room) && Ignore.Equals(Path.GetExtension(room),".tsav"),"Select a saved TSAV project and a production transfer.");
        var book=Json.Deserialize<Dictionary<string,object>>(File.ReadAllText(booking));
        Check((string)book["format"]=="tsav-transfer-1" && book.ContainsKey("show"),"Unknown production transfer.");
        var show=(Dictionary<string,object>)book["show"];
        if(show.ContainsKey("project") && !String.IsNullOrWhiteSpace(show["project"] as string)){
            string project=Path.GetFileName((string)show["project"]);
            Check(Ignore.Equals(project,Path.GetFileName(room)) || Ignore.Equals(project,Path.GetFileNameWithoutExtension(room)), "Select the linked room "+project);
        }
        var files=new Dictionary<string,string>(Ignore){{Booking,booking},{"Room/"+Path.GetFileName(room),room}};
        if(!String.IsNullOrEmpty(assets))AddTree(files,assets,"Assets");
        foreach(var item in files) {
            Safe(item.Key);
            Check((File.GetAttributes(item.Value)&FileAttributes.ReparsePoint)==0,"Select original files only.");
        }
        Check(files.Count<=20000,"Use fewer than 20,001 files.");
        return files;
    }
    static void Create(Dictionary<string,string> files,string path) {
        var manifest=new Dictionary<string,string>(Ignore);
        string temp=path+"."+Guid.NewGuid().ToString("N")+".part";
        try{
            using(var stream=new FileStream(temp,FileMode.CreateNew,FileAccess.Write))
            using(var zip=new ZipArchive(stream,ZipArchiveMode.Create)) {
                foreach(var f in files)
                using(var input=File.OpenRead(f.Value))
                using(var output=zip.CreateEntry(f.Key,CompressionLevel.Fastest).Open())
                    manifest.Add(f.Key,Copy(input,output,input.Length));
                using(var writer=new StreamWriter(zip.CreateEntry(Index).Open(),new UTF8Encoding(false)))
                    writer.Write(Json.Serialize(manifest));
            }
            Read(temp,null);
            File.Move(temp,path);
        } finally {if(File.Exists(temp))File.Delete(temp);}
    }
    static int Read(string path,string dest) {
        using(var stream=File.OpenRead(path))
        using(var zip=new ZipArchive(stream,ZipArchiveMode.Read)){
            var index=zip.GetEntry(Index);
            Check(index!=null && index.Length<=16000000 && zip.Entries.Count<=20001,"Missing or oversized package manifest.");
            Dictionary<string,string> manifest;
            using(var reader=new StreamReader(index.Open()))manifest=Json.Deserialize<Dictionary<string,string>>(reader.ReadToEnd());
            var seen=new HashSet<string>(Ignore);
            long total=0;
            foreach(var entry in zip.Entries) {
                var name=entry.FullName;
                Safe(name);
                Check(seen.Add(name),"Duplicate file.");
                if(name==Index)continue;
                Check(manifest.ContainsKey(name) && (name==Booking || name.StartsWith("Assets/",StringComparison.Ordinal) ||
                    (name.StartsWith("Room/",StringComparison.Ordinal) && name.EndsWith(".tsav",StringComparison.OrdinalIgnoreCase))),"Unexpected file.");
                total=checked(total+entry.Length);
            }
            Check(seen.Contains(Booking)&&manifest.Count==seen.Count-1 && seen.Count(n=>n.StartsWith("Room/"))==1,"Room or package contents missing.");
            if(dest!=null){
                Check(!Directory.Exists(dest)&&!File.Exists(dest),"Choose a new destination.");
                Check(total<=new DriveInfo(Path.GetPathRoot(Path.GetFullPath(dest))).AvailableFreeSpace,"Insufficient space.");
                Directory.CreateDirectory(dest);
            }
            foreach(var entry in zip.Entries){
                if(entry.FullName==Index)continue;
                string file=dest==null?null:Path.Combine(dest,entry.FullName.Replace('/','\\'));
                if(file!=null)Directory.CreateDirectory(Path.GetDirectoryName(file));
                using(var input=entry.Open())
                using(var output=file==null?null:new FileStream(file,FileMode.CreateNew,FileAccess.Write))
                    Check(Copy(input,output,entry.Length)==manifest[entry.FullName],"Checksum mismatch. "+entry.FullName);
            }
            return manifest.Count;
        }
    }

    static string Pick(string title,string filter,string start) {
        using(var pick=new OpenFileDialog {Title=title,Filter=filter,InitialDirectory=start,CheckFileExists=true})
            return pick.ShowDialog()==DialogResult.OK?pick.FileName:null;
    }
    static string Folder(string title){
        using(var pick=new FolderBrowserDialog {Description=title})
            return pick.ShowDialog()==DialogResult.OK?pick.SelectedPath:null;
    }
    static void Restore(string archive,string dest){
        Read(archive,null);
        string temp=dest+".restoring-"+Guid.NewGuid().ToString("N");
        Read(archive,temp);
        Directory.Move(temp,dest);
    }
    static int Run(string[] args){
        if(args.Length==5 && args[0]=="--make"){Create(ListFiles(args[1],args[2],args[3]),args[4]);return 0;}
        if(args.Length==3 && args[0]=="--extract"){Restore(args[1],args[2]);return 0;}
        if(args.Length==2 && args[0]=="--verify"){Read(args[1],null);return 0;}
        if(args.Length==2 && args[0]=="--create"){
            string folder=Path.GetDirectoryName(args[1]);
            string room=Pick("Select the saved room","Planner show|*.tsav",Directory.GetParent(folder).FullName);
            if(room==null)return 0;
            var opt=MessageBox.Show("Add an assets folder? Include all required models, linked media, drawings, fonts and documents together in one dedicated folder. Every file in it will be included.",Title,MessageBoxButtons.YesNoCancel);
            if(opt==DialogResult.Cancel)return 0;
            string assets=opt==DialogResult.Yes?Folder("Select the dedicated production assets folder"):null;
            if(opt==DialogResult.Yes && assets==null)return 0;
            var files=ListFiles(args[1],room,assets);
            if(MessageBox.Show("Package "+files.Count+" files ("+(files.Values.Sum(f=>new FileInfo(f).Length)/1048576.0).ToString("N1")+" MiB) including the booking and its internal costs?\n\n"+room+"\n"+(assets??"Room and booking only")+"\n\nShare only with authorized recipients. Check linked media before sending.",Title,MessageBoxButtons.OKCancel)!=DialogResult.OK)return 0;
            using(var save=new SaveFileDialog {Title="Save a new archive",Filter="Production package|*.zip",InitialDirectory=folder,FileName=Path.GetFileNameWithoutExtension(room)+"-production.zip"}) {
                if(save.ShowDialog()!=DialogResult.OK)return 0;
                Check(!File.Exists(save.FileName),"Choose a new archive name.");
                Create(files,save.FileName);
                MessageBox.Show("Verified "+files.Count+" files.\n"+save.FileName,Title);
            }
        }else{
            string path=Pick("Open a trusted production package","Production package|*.zip",Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
            if(path==null)return 0;
            string baseDir=Folder("Select a destination. Planner will create a new subfolder.");
            if(baseDir==null)return 0;
            string dest=Path.Combine(baseDir,"Production-"+DateTime.Now.ToString("yyyyMMdd-HHmmss"));
            Restore(path,dest);
            MessageBox.Show("Verified and restored to "+dest+"\n\nCopy the room into your shows folder. Open the room, relink external assets and import Booking.json from Portable production.",Title);
        }
        return 0;
    }
    [STAThread]
    static int Main(string[] args){
        try{return Run(args);}
        catch(Exception ex){
            if(args.Length>0 && (args[0]=="--make"||args[0]=="--extract"||args[0]=="--verify"))Console.Error.WriteLine(ex.Message);
            else MessageBox.Show(ex.Message,Title,MessageBoxButtons.OK,MessageBoxIcon.Error);
            return 1;
        }
    }
}
