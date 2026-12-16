# SPDX-License-Identifier: Apache-2.0
"""Run with Python Playwright and Chromium. No device writes."""
import json
from copy import deepcopy
from pathlib import Path
from playwright.sync_api import sync_playwright, expect

root = Path(__file__).resolve().parents[2]
config = json.loads((root / "config/default_config.json").read_text())
writes = []


def serve(route):
    req = route.request
    path = req.url.split("device.test/")[1]
    if path in ("", "app.js", "style.css"):
        return route.fulfill(path=root / "web" / (path or "index.html"))
    if path.startswith("api/v1/config/"):
        key = path.split("/")[-1].replace("-", "_")
        if key in config:
            if req.method == "PUT":
                patch = req.post_data_json
                writes.append(patch)
                for field, value in patch.items():
                    if key == "network":
                        config[key][field].update(value)
                    else:
                        config[key][field] = value
                return route.fulfill(status=204)
            response = deepcopy(config[key])
            if key == "network" and response["cellular"]["password"]:
                response["cellular"]["password"] = "********"
            return route.fulfill(json=response)
    route.fulfill(status=404)


with sync_playwright() as pw:
    browser = pw.chromium.launch(channel="chromium")
    page = browser.new_page()
    page.set_default_timeout(3000)
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.route("**/*", serve)
    page.goto("http://device.test/")
    page.click('[data-page="Network"]')
    priority = page.locator('[name="cellular.priority"]')
    apply = page.locator('button[type="submit"]')
    expect(priority).to_have_value("3")
    expect(page.locator('form input:enabled')).to_have_count(9)
    expect(page.locator('[name="wifi.enabled"]')).not_to_be_checked()
    priority.fill("1")
    apply.click()
    expect(page.locator(".form-note")).to_contain_text("different priorities")
    assert not writes
    page.locator('[name="ethernet.priority"]').fill("3")
    apply.click()
    expect(page.locator(".form-note")).to_contain_text("verified")
    assert writes == [{"ethernet": {"priority": 3}, "cellular": {"priority": 1}}]
    page.locator('[name="wifi.enabled"]').check()
    apply.click()
    expect(apply).to_be_disabled()
    expect(page.locator(".form-note")).to_contain_text("verified")
    assert writes[-1] == {"wifi": {"enabled": True}}
    password = page.locator('[name="cellular.password"]')
    expect(password).to_have_attribute("type", "password")
    page.locator('[name="cellular.authentication"]').select_option("pap")
    password.fill("test-only")
    apply.click()
    expect(password).to_have_value("********")
    assert writes[-1] == {"cellular": {"password": "test-only", "authentication": "pap"}}
    page.locator('[name="cellular.apn"]').fill("iot.example")
    apply.click()
    expect(apply).to_be_disabled()
    expect(page.locator(".form-note")).to_contain_text("verified")
    assert writes[-1] == {"cellular": {"apn": "iot.example"}}
    password.fill("")
    apply.click()
    expect(page.locator(".form-note")).to_contain_text("verified")
    assert writes[-1] == {"cellular": {"password": ""}}
    page.set_viewport_size({"width": 375, "height": 760})
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    page.set_viewport_size({"width": 1280, "height": 800})
    page.click('[data-page="Telemetry"]')
    interval = page.locator('[name="gnss_interval_ms"]')
    expect(interval).to_have_value("10")
    interval.fill("12")
    apply.click()
    expect(page.locator(".form-note")).to_contain_text("verified")
    assert writes[-1] == {"gnss_interval_ms": 12000}
    assert not errors, errors
    browser.close()
    print("Browser tests passed")
