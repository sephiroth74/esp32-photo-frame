// What the frame asks Google, and how it reads the answers. The answers here are made up, in the form that Google documents.
#include "photoframe/drive.h"
#include "test_util.h"

using namespace pf;

static std::string text(const Buffer<char> &buffer) {
  CHECK(buffer.size() && buffer[buffer.size() - 1] == 0 && std::strlen(buffer.data()) == buffer.size() - 1);
  return buffer.size() ? buffer.data() : "";
}
static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

static void test_forms() {
  Buffer<char> form;
  CHECK(write_form("x?", {}, form) && text(form) == "x?");
  CHECK(write_form("", {{"a", ""}}, form) && text(form) == "a=");
  CHECK(write_form("", {{"a", "1 2&3=4"}, {"b", "è~._-+/"}}, form) && text(form) == "a=1%202%263%3D4&b=%C3%A8~._-%2B%2F");

  char out[64];
  const auto encoded = [&](const std::string &from) { return base64url(reinterpret_cast<const uint8_t *>(from.data()), from.size(), out), std::string(out); };
  CHECK(encoded("") == "" && encoded("f") == "Zg" && encoded("fo") == "Zm8" && encoded("foo") == "Zm9v" && encoded("\xfb\xff\xfe") == "-__-");
}

static void test_sign_in() {
  uint8_t random[48];
  for (int i = 0; i < 48; i++)
    random[i] = uint8_t(i * 7 + 200);
  DriveSignIn sign_in;
  CHECK(start_sign_in(random, "192.168.1.40", sign_in));
  const std::string state = sign_in.state;
  CHECK_MSG(state.size() == 35 && state.substr(22) == ".192.168.1.40", "%s", state.c_str());
  CHECK(std::strlen(sign_in.verifier) == 43 && !has(state, std::string(sign_in.verifier).substr(0, 8)));
  CHECK(start_sign_in(random, "PhotoFrame-A7.local:80", sign_in) && std::string(sign_in.state).substr(22) == ".PhotoFrame-A7.local");
  for (const std::string &bad : {std::string(""), std::string(":80"), std::string("a/b"), std::string("a b"), std::string("[::1]"), std::string(90, 'a')})
    CHECK_MSG(!start_sign_in(random, bad.c_str(), sign_in), "%s", bad.c_str());

  // The example of RFC 7636, appendix B: this is the SHA-256 of its verifier.
  const uint8_t digest[32] = {19,  211, 30, 150, 26, 26,  216, 236, 47, 22,  177, 12, 76, 152, 46, 8,
                              118, 168, 120, 173, 109, 241, 68, 86, 110, 225, 137, 74, 203, 112, 249, 195};
  const DriveKey key = {"123-abc.apps.googleusercontent.com", "never in the address", "https://example.com/back/"};
  CHECK(start_sign_in(random, "192.168.1.40", sign_in));
  Buffer<char> address;
  CHECK(write_sign_in(key, sign_in, digest, address));
  const std::string url = text(address);
  CHECK(url.rfind("https://accounts.google.com/o/oauth2/v2/auth?client_id=123-abc.apps.googleusercontent.com&", 0) == 0);
  for (const std::string &part : {std::string("&redirect_uri=https%3A%2F%2Fexample.com%2Fback%2F&"), std::string("&response_type=code&"),
                                  std::string("&scope=https%3A%2F%2Fwww.googleapis.com%2Fauth%2Fdrive.readonly&"), std::string("&access_type=offline&"),
                                  "&state=" + state + "&", std::string("&code_challenge=E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM&"),
                                  std::string("&code_challenge_method=S256")})
    CHECK_MSG(has(url, part), "%s in %s", part.c_str(), url.c_str());
  CHECK(!has(url, "never") && !has(url, sign_in.verifier));
}

static void test_look() {
  Buffer<char> address;
  CHECK(write_drive_look("root", address));
  CHECK(text(address) == "https://www.googleapis.com/drive/v3/files?q=%27root%27%20in%20parents%20and%20trashed%20%3D%20false&pageSize=300"
                         "&orderBy=folder%2Cname_natural&fields=nextPageToken%2Cfiles%28id%2Cname%2CmimeType%29");
  CHECK(write_drive_look("shared", address) && has(text(address), "q=sharedWithMe%20%3D%20true%20and%20trashed%20%3D%20false%20and%20mimeType%20%3D%20"));
  CHECK(write_drive_look("1aB_c-9", address) && has(text(address), "%271aB_c-9%27%20in"));
  for (const std::string &bad : {std::string(""), std::string("a' or 'b"), std::string("a.b"), std::string(80, 'a')})
    CHECK(!valid_drive_id(bad.c_str()) && !write_drive_look(bad.c_str(), address));
  CHECK(valid_drive_id(std::string(79, 'a').c_str()));
}

static void test_tokens() {
  DriveTokens tokens;
  const auto read = [&](int http, const std::string &json) { return read_drive_tokens(http, json.data(), json.size(), tokens); };
  const std::string scope = "\"scope\":\"openid https://www.googleapis.com/auth/drive.readonly\",\"token_type\":\"Bearer\"";
  CHECK(read(200, "{\"access_token\":\"ya29.a\",\"expires_in\":3599,\"refresh_token\":\"1//b\"," + scope + "}") == DriveAnswer::Ok);
  CHECK(!std::strcmp(tokens.access, "ya29.a") && !std::strcmp(tokens.renewal, "1//b") && tokens.seconds == 3599);
  CHECK(read(200, "{\"access_token\":\"ya29.c\",\"expires_in\":3599," + scope + "}") == DriveAnswer::Ok && !*tokens.renewal); // when renewed
  CHECK(read(200, "{\"access_token\":\"" + std::string(2048, 'a') + "\"," + scope + "}") == DriveAnswer::Ok);
  CHECK(read(200, "{\"access_token\":\"x\",\"scope\":\"openid\"}") == DriveAnswer::NoPermission);
  CHECK(read(400, "{\"error\":\"invalid_grant\",\"error_description\":\"Token has been expired or revoked.\"}") == DriveAnswer::SignIn);
  CHECK(read(401, "{\"error\":\"invalid_client\"}") == DriveAnswer::Refused && read(400, "{\"error\":\"invalid_request\"}") == DriveAnswer::Refused);
  CHECK(read(400, "<html>") == DriveAnswer::Refused && read(400, "{\"error\":{\"code\":5}}") == DriveAnswer::Refused);
  for (const int http : {0, -1, 429, 500, 503})
    CHECK(read(http, "") == DriveAnswer::Unreachable);
  for (const std::string &bad : {std::string(""), std::string("[]"), std::string("{}"), "{\"access_token\":\"" + std::string(2049, 'a') + "\"," + scope + "}"})
    CHECK(read(200, bad) == DriveAnswer::Unreachable && !*tokens.access);

  CHECK(drive_answer(200) == DriveAnswer::Ok && drive_answer(401) == DriveAnswer::SignIn && drive_answer(404) == DriveAnswer::Missing);
  CHECK(drive_answer(403) == DriveAnswer::Unreachable && drive_answer(400) == DriveAnswer::Refused && drive_answer(-1) == DriveAnswer::Unreachable);
}

static void test_answers() {
  char account[kMostDriveName] = "";
  const std::string who = "{\"user\":{\"emailAddress\":\"mario@example.com\"}}", nobody = "{\"user\":{}}";
  CHECK(read_drive_account(who.data(), who.size(), account) && !std::strcmp(account, "mario@example.com"));
  CHECK(!read_drive_account(nobody.data(), nobody.size(), account) && !read_drive_account("", 0, account));

  const auto folder = [](const std::string &google) {
    Buffer<char> json;
    return write_drive_folder(google.data(), google.size(), json) ? text(json) : "?";
  };
  const auto file = [](const std::string &id, const std::string &name, const std::string &kind) {
    return "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"mimeType\":\"" + kind + "\"}";
  };
  const std::string kind = "application/vnd.google-apps.folder";
  CHECK(folder("{\"files\":[]}") == "{\"folders\":[],\"photos\":0,\"more\":false}");
  CHECK(folder("{\"nextPageToken\":\"x\",\"files\":[" + file("1a", "Estate \\\"2026\\\"", kind) + "," + file("x'y", "no", kind) + "," +
               file("2", "a.jpg", "image/jpeg") + "," + file("3", "b.PFR1", "application/octet-stream") + "," + file("4", "c.heic", "image/heif") + "," +
               file("5", "d.pdf", "application/pdf") + "," + file("6", ".pfr1", "text/plain") + "]}") ==
        "{\"folders\":[{\"id\":\"1a\",\"name\":\"Estate \\\"2026\\\"\"}],\"photos\":3,\"more\":true}");
  const std::string cut = folder("{\"files\":[" + file("1", "a" + [] { std::string s; for (int i = 0; i < 70; i++) s += "è"; return s; }(), kind) + "]}");
  CHECK_MSG(has(cut, "è\"}]") && cut.size() == std::string("{\"folders\":[{\"id\":\"1\",\"name\":\"\"}],\"photos\":0,\"more\":false}").size() + 127, "%s", cut.c_str());
  CHECK(folder("{}") == "?" && folder("") == "?" && folder("{\"files\":[") == "?");
  std::string many;
  for (int i = 0; i < 300; i++)
    many += (i ? "," : "") + file("id" + std::to_string(i), "Folder " + std::to_string(i), kind);
  memory_reset_peak();
  const size_t before = memory_in_use();
  CHECK(folder("{\"files\":[" + many + "]}").size() > 9000 && memory_in_use() == before);
}

int main() {
  test_forms();
  test_sign_in();
  test_look();
  test_tokens();
  test_answers();
  return test_result();
}
