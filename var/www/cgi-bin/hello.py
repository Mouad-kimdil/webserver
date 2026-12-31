import os

print("Content-Type: text/plain\r\n\r\n", end="")
print("Hello from Python")
print("method:", os.environ.get("REQUEST_METHOD"))
print("query:", os.environ.get("QUERY_STRING"))
