// Copyright TSAV. All Rights Reserved.
// One private stdin request per process. Never persist login details or print
// server replies, crew contacts, credentials or message contents.
using System;
using System.IO;
using System.Net;
using System.Net.Mail;
using System.Text;
using System.Web.Script.Serialization;

internal static class PlannerMail
{
    public sealed class Request
    {
        public string host, from, username, password, to, subject, text, calendar;
        public int port;
        public bool check;
    }
    static MailAddress Address(string input)
    {
        if (String.IsNullOrWhiteSpace(input) || input.IndexOfAny(new char[]{'\r','\n',',',';'})>=0) throw new FormatException();
        var address = new MailAddress(input);
        if (!address.Address.Equals(input, StringComparison.OrdinalIgnoreCase)) throw new FormatException();
        return address;
    }
    public static int Main()
    {
        try
        {
            string raw;
            using(var reader = new StreamReader(Console.OpenStandardInput(),new UTF8Encoding(false,true))) raw=reader.ReadToEnd();
            var r=new JavaScriptSerializer().Deserialize<Request>(raw);
            if(r==null || Uri.CheckHostName(r.host)==UriHostNameType.Unknown || r.port<1 || r.port>65535 ||
                String.IsNullOrWhiteSpace(r.subject) || String.IsNullOrWhiteSpace(r.text) ||
                r.subject.Length>240 || r.subject.Contains("\n") || r.subject.Contains("\r")) return 2;
            // A local test sink or relay may accept plaintext on loopback only.
            bool local=r.host=="127.0.0.1" && String.IsNullOrEmpty(r.password) && String.IsNullOrEmpty(r.username);
            if(String.IsNullOrEmpty(r.password)!=String.IsNullOrEmpty(r.username))return 2;
            using(var message=new MailMessage(Address(r.from),Address(r.to)))
            using(var smtp=new SmtpClient(r.host,r.port))
            {
                message.SubjectEncoding=message.BodyEncoding=Encoding.UTF8;
                message.Subject=r.subject;
                message.Body=r.text;
                if(!String.IsNullOrEmpty(r.calendar))
                    message.Attachments.Add(new Attachment(new MemoryStream(Encoding.UTF8.GetBytes(r.calendar)),"My-schedule.ics","text/calendar"));
                smtp.DeliveryMethod=SmtpDeliveryMethod.Network;
                smtp.UseDefaultCredentials=false;
                smtp.EnableSsl=!local;
                smtp.Timeout=25000;
                if(!String.IsNullOrEmpty(r.username)) smtp.Credentials=new NetworkCredential(r.username,r.password);
                if(!r.check)smtp.Send(message);
                return 0;
            }
        }
        catch(SmtpFailedRecipientException){return 4;}
        catch(SmtpException){return 3;}
        catch(Exception){return 2;}
    }
}
