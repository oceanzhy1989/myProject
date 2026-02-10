"""
Email Sender Program
Sends emails via SMTP with user-provided content.
"""

import smtplib
import sys
from email.mime.text import MIMEText
from email.mime.multipart import MIMEMultipart


def get_user_input():
    """Collect email details from the user via interactive input."""
    print("=== Email Sender ===\n")

    smtp_server = input("SMTP server (e.g. smtp.gmail.com): ").strip()
    smtp_port = input("SMTP port (e.g. 587 for TLS, 465 for SSL): ").strip()
    use_ssl = smtp_port == "465"

    sender_email = input("Your email address: ").strip()
    sender_password = input("Your email password (or app password): ").strip()

    recipient_email = input("Recipient email address: ").strip()
    subject = input("Email subject: ").strip()

    print("Enter email body (type 'END' on a new line to finish):")
    lines = []
    while True:
        line = input()
        if line.strip() == "END":
            break
        lines.append(line)
    body = "\n".join(lines)

    return {
        "smtp_server": smtp_server,
        "smtp_port": int(smtp_port),
        "use_ssl": use_ssl,
        "sender_email": sender_email,
        "sender_password": sender_password,
        "recipient_email": recipient_email,
        "subject": subject,
        "body": body,
    }


def send_email(config):
    """Send an email using the provided configuration."""
    msg = MIMEMultipart()
    msg["From"] = config["sender_email"]
    msg["To"] = config["recipient_email"]
    msg["Subject"] = config["subject"]
    msg.attach(MIMEText(config["body"], "plain"))

    try:
        if config["use_ssl"]:
            server = smtplib.SMTP_SSL(config["smtp_server"], config["smtp_port"])
        else:
            server = smtplib.SMTP(config["smtp_server"], config["smtp_port"])
            server.starttls()

        server.login(config["sender_email"], config["sender_password"])
        server.sendmail(
            config["sender_email"], config["recipient_email"], msg.as_string()
        )
        server.quit()
        print("\nEmail sent successfully!")
    except smtplib.SMTPAuthenticationError:
        print("\nError: Authentication failed. Check your email and password.", file=sys.stderr)
        sys.exit(1)
    except smtplib.SMTPException as e:
        print(f"\nSMTP error: {e}", file=sys.stderr)
        sys.exit(1)
    except OSError as e:
        print(f"\nConnection error: {e}", file=sys.stderr)
        sys.exit(1)


def main():
    config = get_user_input()

    print(f"\nFrom:    {config['sender_email']}")
    print(f"To:      {config['recipient_email']}")
    print(f"Subject: {config['subject']}")
    print(f"Body:\n{config['body']}")

    confirm = input("\nSend this email? (y/n): ").strip().lower()
    if confirm == "y":
        send_email(config)
    else:
        print("Email cancelled.")


if __name__ == "__main__":
    main()
