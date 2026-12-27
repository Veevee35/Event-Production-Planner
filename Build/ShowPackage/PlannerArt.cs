// Read one locally selected page. Never send source paths or PDF files to a web client.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Windows.Forms;
using Windows.Data.Pdf;
using Windows.Storage.Streams;

internal static class PlannerArt {
    static void Write(Image input,string output) {
        double scale=Math.Min(1,2400.0/Math.Max(input.Width,input.Height));
        using(var bitmap=new Bitmap(Math.Max(1,(int)(input.Width*scale)),Math.Max(1,(int)(input.Height*scale)))) {
            using(var g=Graphics.FromImage(bitmap)) {
                g.Clear(Color.White);
                g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
                g.DrawImage(input,0,0,bitmap.Width,bitmap.Height);
            }
            bitmap.Save(output,ImageFormat.Jpeg);
        }
    }
    static void Draw(string src,string output,int page) {
        if(!Path.GetExtension(src).Equals(".pdf",StringComparison.OrdinalIgnoreCase)) {
            using(var image=Image.FromFile(src))Write(image,output);
            return;
        }
        // Keep the local handle open while WinRT reads the selected page. A
        // StorageFile broker lookup can fail on otherwise readable drawings.
        using(var input=File.OpenRead(src))
        using(var file=input.AsRandomAccessStream()) {
            var doc=PdfDocument.LoadFromStreamAsync(file).AsTask().GetAwaiter().GetResult();
            if(page<1||page>doc.PageCount)throw new FormatException("Page is outside the drawing.");
            using(var sheet=doc.GetPage((uint)page-1))
            using(var stream=new InMemoryRandomAccessStream()) {
                var options=new PdfPageRenderOptions();
                if(sheet.Size.Width>sheet.Size.Height)options.DestinationWidth=2400;
                else options.DestinationHeight=2400;
                sheet.RenderToStreamAsync(stream,options).AsTask().GetAwaiter().GetResult();
                stream.Seek(0);
                using(var net=stream.AsStreamForRead())
                using(var image=Image.FromStream(net))Write(image,output);
            }
        }
    }
    [STAThread] static int Main(string[] args) {
        try {
            if(args.Length<2||!Path.GetExtension(args[0]).Equals(".jpg",StringComparison.OrdinalIgnoreCase)||File.Exists(args[0]))return 1;
            string src;
            if(args.Length==3)src=args[2];
            else using(var dialog=new OpenFileDialog{Title="Choose a drawing or artwork",Filter="Drawing or image|*.pdf;*.png;*.jpg;*.jpeg;*.bmp;*.tiff",RestoreDirectory=true}) {
                if(dialog.ShowDialog()!=DialogResult.OK)return 2;
                src=dialog.FileName;
            }
            Draw(src,args[0],int.Parse(args[1]));return 0;
        } catch(Exception) {return 1;}
    }
}
