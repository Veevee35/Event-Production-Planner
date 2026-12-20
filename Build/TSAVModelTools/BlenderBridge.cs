// Copyright TSAV. All Rights Reserved.
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
static partial class Converter {
    static string BlenderPath() {
        var root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"Blender Foundation");
        if(!Directory.Exists(root))return null;
        string[] folders=Directory.GetDirectories(root,"Blender *");
        Array.Sort(folders,StringComparer.OrdinalIgnoreCase);Array.Reverse(folders);
        foreach(string folder in folders){
            var path=Path.Combine(folder,"blender.exe");
            if(File.Exists(path))return path;
        }
        return null;
    }
    static int Blender(string file,string target) {
        var exe=BlenderPath();
        Require(exe!=null,"FBX, PLY, USD, ABC and BLEND require Blender under Program Files. You can export GLB or OBJ instead.");
        string script=Path.Combine(Path.GetTempPath(),"TSAV-Bridge-"+Guid.NewGuid().ToString("N")+".py");
        try {
            using(Stream input=Assembly.GetExecutingAssembly().GetManifestResourceStream("BlenderBridge.py"))
            using(FileStream output=File.Open(script,FileMode.CreateNew,FileAccess.Write,FileShare.None))input.CopyTo(output);
            file=Path.GetFullPath(file);
            target=Path.GetFullPath(target);
            var start=new ProcessStartInfo {
                FileName=exe,
                Arguments="--background --factory-startup --disable-autoexec --python-exit-code 1 --python \""+script+"\" -- \""+file+"\" \""+target+"\"",
                WorkingDirectory=Path.GetDirectoryName(exe),
                UseShellExecute=false,
                CreateNoWindow=true,
                WindowStyle=ProcessWindowStyle.Hidden,
                RedirectStandardOutput=true,
                RedirectStandardError=true
            };
            using(var process=new Process {StartInfo=start}){
                StringBuilder errors=new StringBuilder();
                DataReceivedEventHandler log=delegate(object source,DataReceivedEventArgs e){
                    if(e.Data!=null && e.Data.Contains("ValueError:"))lock(errors)errors.AppendLine(e.Data.Substring(e.Data.IndexOf("ValueError:")+11));
                };
                process.OutputDataReceived+=log;
                process.ErrorDataReceived+=log;
                process.Start();
                process.BeginOutputReadLine();process.BeginErrorReadLine();
                if(!process.WaitForExit(180000)){
                    process.Kill();
                    Require(false,"Conversion exceeded three minutes. Export a smaller GLB and try again.");
                }
                process.WaitForExit();
                Require(process.ExitCode==0 && File.Exists(target) && new FileInfo(target).Length>16,
                    errors.Length==0?"Blender could not convert the model. Check your installed version, or export a GLB.":errors.ToString().Trim());
            }
            return 0;
        } finally {File.Delete(script);}
    }
}
