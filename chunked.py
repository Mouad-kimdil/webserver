import socket

def send_chunked_request(host="127.0.0.1", port=8081, path="/"):
    # Create the socket
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.connect((host, port))

    # Build HTTP request headers
    headers = (
        f"POST {path} HTTP/1.1\r\n"
        f"Host: {host}:{port}\r\n"
        f"User-Agent: ChunkedTestClient/1.0\r\n"
        f"Transfer-Encoding: chunked\r\n"
        f"Content-Type: text/plain\r\n"
        f"Connection: close\r\n"
        f"\r\n"
    )
    s.sendall(headers.encode())

    # Define some chunks to send
    chunks = [
        b"Hello, ",
        b"this is a ",
        b"chunked body ",
        b"sent manually!"
    ]

    # Send each chunk
    for chunk in chunks:
        chunk_size = f"{len(chunk):X}\r\n".encode()  # hex size + CRLF
        s.sendall(chunk_size + chunk + b"\r\n")

    # Final zero-length chunk signals end
    s.sendall(b"0\r\n\r\n")

    # Read the response
    response = b""
    while True:
        data = s.recv(4096)
        if not data:
            break
        response += data

    print("==== Server Response ====")
    print(response.decode(errors="replace"))
    print("==========================")

    s.close()


if __name__ == "__main__":
    # If your server is local, use 127.0.0.1 instead of 0.0.0.0
    send_chunked_request("127.0.0.1", 8081, "/test")

