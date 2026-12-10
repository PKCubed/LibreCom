<?php

namespace Tests\Feature;

use Tests\TestCase;

class HubHelloTest extends TestCase
{
    public function test_the_hello_world_page_displays_the_laravel_greeting(): void
    {
        $this->withoutVite()
            ->get('/hello-world')
            ->assertOk()
            ->assertSeeText('Hello from LibreCom!');
    }
}
