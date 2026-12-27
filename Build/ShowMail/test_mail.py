"""Run python -B Build/ShowMail/test_mail.py path/to/PlannerMail.exe on Windows.

All SMTP traffic goes to a temporary IPv4 loopback sink with no forwarding,
authentication or persistence. No mail account or extra packages are needed.
"""
import argparse
from email import policy
from email.parser import BytesParser
import json
from pathlib import Path
import socketserver
import subprocess
import threading
import unittest


HOST = "127.0.0.1"
SENDER = "scheduler@example.invalid"
RECIPIENT = "crew@example.invalid"
SUBJECT = "Updated call sheet · Révision 2"
BODY = "Hello José,\r\nMünchen → Montréal at 09:30.\r\n.Check the loading dock."
CALENDAR = "\r\n".join([
    "BEGIN:VCALENDAR", "VERSION:2.0", "PRODID:-//Planner//Mail QA//EN",
    "BEGIN:VEVENT", "UID:shift1@example.invalid", "DTSTAMP:20270101T080000Z",
    "DTSTART:20270102T153000Z", "DTEND:20270102T193000Z",
    "SUMMARY:José – warehouse call", "END:VEVENT", "END:VCALENDAR", ""
])


class SMTPHandler(socketserver.StreamRequestHandler):
    timeout = 5

    def handle(self):
        server = self.server
        server.connections += 1
        self.wfile.write(b"220 loopback.example.invalid ESMTP\r\n")
        while True:
            line = self.rfile.readline(8192)
            if not line:
                break
            command = line.split(None, 1)[0].upper()
            reply = b"250 OK\r\n"
            if command in (b"EHLO", b"HELO"):
                reply = b"250 loopback.example.invalid\r\n"
            elif command == b"MAIL":
                server.envelope.append(line.rstrip())
            elif command == b"RCPT":
                server.envelope.append(line.rstrip())
                if server.reject == "recipient":
                    reply = b"550 5.1.1 Unknown recipient\r\n"
            elif command == b"DATA":
                self.wfile.write(b"354 Send message\r\n")
                message = bytearray()
                while True:
                    chunk = self.rfile.readline(8192)
                    if not chunk:
                        return
                    if chunk == b".\r\n":
                        break
                    message.extend(chunk[1:] if chunk.startswith(b"..") else chunk)
                if server.reject == "data":
                    reply = b"451 4.3.0 Temporary failure\r\n"
                else:
                    server.accepted.append(bytes(message))
            elif command == b"QUIT":
                self.wfile.write(b"221 Goodbye\r\n")
                return
            elif command not in (b"NOOP", b"RSET"):
                reply = b"502 Command unsupported\r\n"
            self.wfile.write(reply)


class MailTests(unittest.TestCase):
    exe = None

    def setUp(self):
        if self.exe is None:
            self.skipTest("Run test_mail.py with a built PlannerMail.exe path")
        self.sink = socketserver.TCPServer((HOST, 0), SMTPHandler)
        self.addCleanup(self.sink.server_close)
        self.sink.connections = 0
        self.sink.reject = ""
        self.sink.envelope = []
        self.sink.accepted = []
        worker = threading.Thread(target=self.sink.serve_forever, args=(0.02,), daemon=True)
        worker.start()
        self.addCleanup(worker.join, 2)
        self.addCleanup(self.sink.shutdown)

    def invoke(self, expected, **overrides):
        request = {"from": SENDER, "to": RECIPIENT, "subject": SUBJECT,
                   "text": BODY, "calendar": CALENDAR, **overrides,
                   "host": HOST, "port": self.sink.server_address[1]}
        result = subprocess.run(
            [str(self.exe)], input=json.dumps(request, ensure_ascii=False).encode("utf-8"),
            capture_output=True, timeout=30, check=False)
        self.assertEqual(result.returncode, expected)
        self.assertEqual((result.stdout, result.stderr), (b"", b""))

    def test_personal_calendar_delivery(self):
        self.invoke(0)
        self.assertEqual(self.sink.connections, 1)
        self.assertEqual(len(self.sink.envelope), 2)
        for address, line in zip((SENDER, RECIPIENT), self.sink.envelope):
            self.assertIn(f"<{address}>".encode("ascii"), line)
        self.assertEqual(len(self.sink.accepted), 1)
        msg = BytesParser(policy=policy.default).parsebytes(self.sink.accepted[0])
        self.assertEqual(msg["Subject"], SUBJECT)
        self.assertEqual(msg["To"], RECIPIENT)
        self.assertEqual(msg["From"], SENDER)
        self.assertEqual(msg.get_body(("plain",)).get_content().rstrip("\r\n"), BODY)
        attachment, = msg.iter_attachments()
        self.assertEqual(attachment.get_content_type(), "text/calendar")
        self.assertEqual(attachment.get_filename(), "My-schedule.ics")
        self.assertEqual(attachment.get_payload(decode=True), CALENDAR.encode("utf-8"))

    def test_invitation_without_attachment(self):
        self.invoke(0, calendar="")
        self.assertEqual(len(self.sink.accepted), 1)
        msg = BytesParser(policy=policy.default).parsebytes(self.sink.accepted[0])
        self.assertEqual(list(msg.iter_attachments()), [])
        self.assertEqual(msg.get_content().rstrip("\r\n"), BODY)

    def test_validation_only_skips_delivery(self):
        self.invoke(0, check=True)
        self.assertEqual(self.sink.connections, 0)

    def test_invalid_headers_rejected_before_connecting(self):
        for values in ({"from": "no-at-sign"}, {"to": ""},
                       {"to": f"{RECIPIENT},other@example.invalid"},
                       {"to": f"{RECIPIENT}\r\nCc: other@example.invalid"},
                       {"subject": f"{SUBJECT}\nBcc: other@example.invalid"}):
            with self.subTest(values=values):
                self.invoke(2, **values)
        self.assertEqual(self.sink.connections, 0)

    def test_rejected_recipient(self):
        self.sink.reject = "recipient"
        self.invoke(4)
        self.assertEqual(self.sink.connections, 1)
        self.assertEqual(self.sink.accepted, [])

    def test_temporary_delivery_failure(self):
        self.sink.reject = "data"
        self.invoke(3)
        self.assertEqual(self.sink.connections, 1)
        self.assertEqual(self.sink.accepted, [])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, help="Built PlannerMail.exe")
    MailTests.exe = parser.parse_args().exe.resolve(strict=True)
    unittest.main(argv=["test_mail.py"], verbosity=2)
