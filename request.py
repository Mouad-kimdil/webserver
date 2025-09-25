# save_as: request_raw_socket.py
import socket

HOST = "127.0.0.1"
PORT = 8080
PATH = "/index.html"

req_lines = [
    f"GET   {PATH} HTTP/1.1",
    f"Host: {HOST}:{PORT}",
    "User-Agent: simple-test-client/1.0",
    "Accept: */*",
    "Connection: close",   # ask server to close connection after response
    "",  # blank line = end of headers
    ""
]
request = "\r\n".join(req_lines).encode("ascii")

with socket.create_connection((HOST, PORT), timeout=5) as sock:
    sock.sendall(request)
    # read until socket closed by server
    chunks = []
    while True:
        data = sock.recv(4096)
        if not data:
            break
        chunks.append(data)
    raw = b"".join(chunks)

# split headers and body
header_end = raw.find(b"\r\n\r\n")
if header_end != -1:
    header_block = raw[:header_end].decode("iso-8859-1")
    body = raw[header_end+4:]
else:
    header_block = raw.decode("iso-8859-1")
    body = b""

print("=== RESPONSE HEADERS ===")
print(header_block)
print("========================")

# Save body to file
with open("index.html", "wb") as f:
    f.write(body)

print("Saved response body to index.html")

