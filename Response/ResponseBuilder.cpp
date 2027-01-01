#include "ResponseBuilder.hpp"

ResponseBuilder::ResponseBuilder() : _statusCode(200) {}

ResponseBuilder& ResponseBuilder::setStatusCode(int code) {
	_statusCode = code;
	return (*this);
}

ResponseBuilder& ResponseBuilder::setHeader(const std::string &key, const std::string &value) {
	_headers[key] = value;
	return (*this);
}

ResponseBuilder& ResponseBuilder::setBody(const std::string &body) {
	_body = body;
	return (*this);
}

ResponseBuilder& ResponseBuilder::setContentType(const std::string &contentType) {
	_headers["Content-Type"] = contentType;
	return (*this);
}

std::string ResponseBuilder::getStatusLine(int code) {
	std::ostringstream	oss;
	oss << "HTTP/1.1 " << code << " ";
		
	switch (code) {
		case 200: oss << "OK"; break;
		case 201: oss << "Created"; break;
		case 204: oss << "No Content"; break;
		case 301: oss << "Moved Permanently"; break;
		case 302: oss << "Found"; break;
		case 303: oss << "See Other"; break;
		case 304: oss << "Not Modified"; break;
		case 307: oss << "Temporary Redirect"; break;
		case 308: oss << "Permanent Redirect"; break;
		case 400: oss << "Bad Request"; break;
		case 403: oss << "Forbidden"; break;
		case 404: oss << "Not Found"; break;
		case 405: oss << "Method Not Allowed"; break;
		case 413: oss << "Payload Too Large"; break;
		case 500: oss << "Internal Server Error"; break;
		case 501: oss << "Not Implemented"; break;
		case 502: oss << "Bad Gateway"; break;
		case 504: oss << "Gateway Timeout"; break;
		default: oss << "Error"; break;
	}
		
	oss << "\r\n";
	return (oss.str());
}

std::string ResponseBuilder::build() {
	std::ostringstream	response;
	// Status line
	response << getStatusLine(_statusCode);
	// Set Content-Length if body exists
	if (!_body.empty()) {
		std::ostringstream	lengthStream;
		lengthStream << _body.length();
		_headers["Content-Length"] = lengthStream.str();
	}
	// Headers
	for (std::map<std::string, std::string>::iterator it = _headers.begin();
		 it != _headers.end(); ++it) {
		response << it->first << ": " << it->second << "\r\n";
	}
	// Empty line
	response << "\r\n";
	// Body
	if (!_body.empty()) {
		response << _body;
	}
	return (response.str());
}